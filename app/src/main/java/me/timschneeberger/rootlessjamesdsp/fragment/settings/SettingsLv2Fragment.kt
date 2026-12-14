package me.timschneeberger.rootlessjamesdsp.fragment.settings

import android.content.Intent
import android.net.Uri
import android.os.Bundle
import androidx.activity.result.contract.ActivityResultContracts
import androidx.lifecycle.lifecycleScope
import androidx.preference.Preference
import androidx.preference.PreferenceCategory
import androidx.preference.PreferenceScreen
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import me.timschneeberger.rootlessjamesdsp.interop.JamesDspWrapper
import me.timschneeberger.rootlessjamesdsp.utils.Constants
import me.timschneeberger.rootlessjamesdsp.utils.extensions.ContextExtensions.sendLocalBroadcast
import timber.log.Timber
import java.io.BufferedInputStream
import java.io.File
import java.io.FileOutputStream
import java.util.zip.ZipInputStream

/** Rootless LV2 bundle manager. Imports standard .lv2 bundles from ZIP archives. */
class SettingsLv2Fragment : SettingsBaseFragment() {
    private lateinit var statusPreference: Preference
    private lateinit var activePreference: Preference
    private lateinit var unloadPreference: Preference

    private val importLauncher = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) importBundle(uri)
    }

    override fun onCreatePreferences(savedInstanceState: Bundle?, rootKey: String?) {
        val screen: PreferenceScreen = preferenceManager.createPreferenceScreen(requireContext())
        val category = PreferenceCategory(requireContext()).apply {
            title = "LV2 plug-ins"
            summary = "One active stereo plugin · Rootless · ARM64"
        }
        screen.addPreference(category)

        statusPreference = Preference(requireContext()).apply {
            title = "Host status"
            summary = "Checking native LV2 support…"
            isSelectable = false
        }
        category.addPreference(statusPreference)

        val importPreference = Preference(requireContext()).apply {
            title = "Import LV2 bundle"
            summary = "Select a ZIP containing a standard .lv2 bundle"
            setOnPreferenceClickListener {
                importLauncher.launch(arrayOf("application/zip", "application/octet-stream", "*/*"))
                true
            }
        }
        category.addPreference(importPreference)

        activePreference = Preference(requireContext()).apply {
            title = "Selected plug-in"
            isSelectable = false
        }
        category.addPreference(activePreference)

        unloadPreference = Preference(requireContext()).apply {
            title = "Unload LV2 plug-in"
            summary = "Remove the active plug-in from the DSP chain"
            setOnPreferenceClickListener {
                requireContext().getSharedPreferences(PREFS_NAME, 0).edit()
                    .remove(KEY_BUNDLE).remove(KEY_URI).putString(KEY_LOAD_STATE, "unloaded").apply()
                requireContext().sendLocalBroadcast(Intent(Constants.ACTION_LV2_UNLOAD_PLUGIN))
                refreshStatus()
                true
            }
        }
        category.addPreference(unloadPreference)
        preferenceScreen = screen
        refreshStatus()
    }

    override fun onResume() {
        super.onResume()
        refreshStatus()
    }

    private fun refreshStatus() {
        val prefs = requireContext().getSharedPreferences(PREFS_NAME, 0)
        val bundle = prefs.getString(KEY_BUNDLE, null)
        val uri = prefs.getString(KEY_URI, null)
        activePreference.summary = uri ?: "None"
        unloadPreference.isEnabled = !uri.isNullOrBlank()
        val loadState = prefs.getString(KEY_LOAD_STATE, "pending")
        statusPreference.summary = when {
            bundle == null -> "ARM64 native host requires the LV2 dependencies in the APK build"
            loadState == "active" -> "Active · " + File(bundle).name
            loadState == "failed" -> "Load failed · check the plugin ABI and Android LV2 compatibility"
            loadState == "unloaded" -> "Plugin unloaded"
            else -> "Saved · will load when the Rootless audio service starts"
        }
    }

    private fun importBundle(uri: Uri) {
        statusPreference.summary = "Importing and scanning bundle…"
        viewLifecycleOwner.lifecycleScope.launch {
            val result = withContext(Dispatchers.IO) {
                runCatching {
                    val bundle = extractBundle(uri)
                    val listing = JamesDspWrapper.lv2ListBundle(bundle.absolutePath)
                    if (listing.startsWith("#ERROR")) error("Lilv scan failed: $listing")
                    val plugins = listing.lineSequence().filter { it.isNotBlank() }.mapNotNull { line ->
                        val parts = line.split('\t', limit = 3)
                        if (parts.size < 2 || parts[0].isBlank()) null
                        else PluginEntry(parts[0], parts[1])
                    }.toList()
                    if (plugins.isEmpty()) error("No LV2 plug-ins found in this bundle")
                    bundle to plugins
                }
            }
            result.onSuccess { (bundle, plugins) ->
                statusPreference.summary = "Found " + plugins.size + " plug-in(s) in " + bundle.name
                showPluginPicker(bundle, plugins)
            }.onFailure {
                Timber.e(it, "LV2 bundle import failed")
                statusPreference.summary = "Import failed: " + (it.message ?: "unknown error")
            }
        }
    }

    private fun showPluginPicker(bundle: File, plugins: List<PluginEntry>) {
        val labels = plugins.map { it.name + "\n" + it.uri }.toTypedArray()
        androidx.appcompat.app.AlertDialog.Builder(requireContext())
            .setTitle("Select LV2 plug-in")
            .setItems(labels) { _, which ->
                val plugin = plugins[which]
                requireContext().getSharedPreferences(PREFS_NAME, 0).edit()
                    .putString(KEY_BUNDLE, bundle.absolutePath)
                    .putString(KEY_URI, plugin.uri)
                    .putString(KEY_LOAD_STATE, "pending")
                    .apply()
                requireContext().sendLocalBroadcast(Intent(Constants.ACTION_LV2_LOAD_PLUGIN).apply {
                    putExtra(Constants.EXTRA_LV2_BUNDLE_PATH, bundle.absolutePath)
                    putExtra(Constants.EXTRA_LV2_PLUGIN_URI, plugin.uri)
                })
                activePreference.summary = plugin.name + "\n" + plugin.uri
                statusPreference.summary = "Load requested · " + plugin.name
                unloadPreference.isEnabled = true
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun extractBundle(uri: Uri): File {
        val root = File(requireContext().filesDir, "lv2").apply { mkdirs() }
        val staging = File(root, ".import-" + System.currentTimeMillis()).apply { mkdirs() }
        var totalBytes = 0L
        var entries = 0
        try {
            val input = requireContext().contentResolver.openInputStream(uri)
                ?: error("Cannot open selected archive")
            ZipInputStream(BufferedInputStream(input)).use { zip ->
                val buffer = ByteArray(16 * 1024)
                while (true) {
                    val entry = zip.nextEntry ?: break
                    entries++
                    if (entries > MAX_ENTRIES) error("Archive contains too many entries")
                    val destination = File(staging, entry.name).canonicalFile
                    val safePrefix = staging.canonicalPath + File.separator
                    if (!destination.path.startsWith(safePrefix) && destination != staging.canonicalFile)
                        throw SecurityException("Unsafe path in ZIP archive")
                    if (entry.isDirectory) destination.mkdirs()
                    else {
                        destination.parentFile?.mkdirs()
                        destination.setReadable(true, true)
                        if (destination.extension.equals("so", ignoreCase = true))
                            destination.setExecutable(true, true)
                        FileOutputStream(destination).use { output ->
                            while (true) {
                                val count = zip.read(buffer)
                                if (count < 0) break
                                totalBytes += count
                                if (totalBytes > MAX_UNCOMPRESSED_BYTES)
                                    error("Uncompressed bundle exceeds 128 MB")
                                output.write(buffer, 0, count)
                            }
                        }
                    }
                    zip.closeEntry()
                }
            }
            val manifest = staging.walkTopDown().firstOrNull { it.isFile && it.name == "manifest.ttl" }
                ?: error("ZIP does not contain manifest.ttl")
            val bundleDir = manifest.parentFile ?: error("Invalid LV2 bundle directory")
            val baseName = bundleDir.name.removeSuffix(".lv2").ifBlank { "ImportedPlugin" }
                .replace(Regex("[^A-Za-z0-9._-]"), "_")
            var target = File(root, baseName + ".lv2")
            if (target.exists()) target = File(root, baseName + "-" + System.currentTimeMillis() + ".lv2")
            if (!bundleDir.renameTo(target)) error("Could not move bundle into app-private storage")
            staging.deleteRecursively()
            return target
        } catch (ex: Exception) {
            staging.deleteRecursively()
            throw ex
        }
    }

    private data class PluginEntry(val uri: String, val name: String)

    companion object {
        private const val PREFS_NAME = "sonicmoon_lv2"
        private const val KEY_BUNDLE = "bundle_path"
        private const val KEY_URI = "plugin_uri"
        private const val KEY_LOAD_STATE = "load_state"
        private const val MAX_ENTRIES = 2048
        private const val MAX_UNCOMPRESSED_BYTES = 128L * 1024L * 1024L
    }
}
