package me.timschneeberger.rootlessjamesdsp.liveprog

import android.content.Context
import android.view.LayoutInflater
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import com.google.android.material.tabs.TabLayout
import me.timschneeberger.rootlessjamesdsp.R
import me.timschneeberger.rootlessjamesdsp.databinding.DialogEelDiagnosticsBinding

/**
 * Reusable report window. It shows the same content from the editor and from
 * the parameter screen:
 * - header with the state (ready, warnings, blocked) and the counts
 * - tab "diagnostics" with errors and warnings
 * - tab "analytics" with profile, section metrics and memory estimate
 *
 * The dialog only reads the static report. Nothing is compiled or measured.
 */
class EelDiagnosticsDialog(
    private val context: Context,
    private val report: EelScriptAnalyzer.Report
) {
    fun show() {
        val binding = DialogEelDiagnosticsBinding.inflate(LayoutInflater.from(context))

        binding.statusText.text = EelReportFormatter.statusLabel(context, report.status)
        binding.summaryText.text = EelReportFormatter.summary(context, report)

        val diagnostics = EelReportFormatter.diagnostics(context, report)
        val analytics = EelReportFormatter.analytics(context, report)

        binding.contentText.text = diagnostics

        binding.tabLayout.addTab(binding.tabLayout.newTab()
            .setText(R.string.diagnose_tab_diagnostics))
        binding.tabLayout.addTab(binding.tabLayout.newTab()
            .setText(R.string.diagnose_tab_analytics))
        binding.tabLayout.addOnTabSelectedListener(object : TabLayout.OnTabSelectedListener {
            override fun onTabSelected(tab: TabLayout.Tab) {
                binding.contentText.text =
                    if (tab.position == 0) diagnostics else analytics
                binding.contentScroll.scrollTo(0, 0)
            }

            override fun onTabUnselected(tab: TabLayout.Tab) {}

            override fun onTabReselected(tab: TabLayout.Tab) {}
        })

        /* Keep the dialog small enough on short screens; the text scrolls. */
        val height = (context.resources.displayMetrics.heightPixels * 0.4f).toInt()
        binding.contentScroll.layoutParams = binding.contentScroll.layoutParams.apply {
            this.height = height
        }

        MaterialAlertDialogBuilder(context)
            .setTitle(R.string.diagnose_title)
            .setView(binding.root)
            .setPositiveButton(android.R.string.ok, null)
            .show()
    }

    companion object {
        fun show(context: Context, report: EelScriptAnalyzer.Report) {
            EelDiagnosticsDialog(context, report).show()
        }
    }
}
