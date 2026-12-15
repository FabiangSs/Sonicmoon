package me.timschneeberger.rootlessjamesdsp.liveprog

import android.content.Context
import me.timschneeberger.rootlessjamesdsp.R
import java.util.Locale

/**
 * Turns [EelScriptAnalyzer.Report] into readable Spanish text.
 *
 * The dialog shows two parts: diagnostics (errors and warnings) and analytics
 * (profile, section metrics and the block memory estimate). The text is built
 * from strings.xml, so labels and templates stay translatable.
 */
object EelReportFormatter {

    fun statusLabel(context: Context, status: EelScriptAnalyzer.Status): String {
        return context.getString(
            when (status) {
                EelScriptAnalyzer.Status.READY -> R.string.diagnose_ready
                EelScriptAnalyzer.Status.WITH_WARNINGS -> R.string.diagnose_warnings
                EelScriptAnalyzer.Status.BLOCKED -> R.string.diagnose_blocked
            }
        )
    }

    fun summary(context: Context, report: EelScriptAnalyzer.Report): String {
        return context.getString(
            R.string.diagnose_status_summary,
            report.errorCount,
            report.warningCount
        )
    }

    fun diagnostics(context: Context, report: EelScriptAnalyzer.Report): String {
        return buildString {
            if (report.issues.isEmpty()) {
                append(context.getString(R.string.diagnose_no_issues))
                return@buildString
            }

            if (report.errors.isNotEmpty()) {
                appendLine(context.getString(R.string.diagnose_section_errors))
                report.errors.forEach { appendIssue(context, it) }
                appendLine()
            }
            if (report.warnings.isNotEmpty()) {
                appendLine(context.getString(R.string.diagnose_section_warnings))
                report.warnings.forEach { appendIssue(context, it) }
            }
        }.trimEnd()
    }

    fun analytics(context: Context, report: EelScriptAnalyzer.Report): String {
        val analytics = report.analytics
        return buildString {
            appendLine(context.getString(R.string.diagnose_analytics_profile, analytics.profile))
            appendLine(
                context.getString(
                    R.string.diagnose_analytics_totals,
                    analytics.statements,
                    analytics.calls,
                    analytics.loops,
                    analytics.sliders
                )
            )
            appendLine()

            appendLine(context.getString(R.string.diagnose_analytics_sections))
            analytics.sections.forEach { (name, metrics) ->
                appendLine(
                    context.getString(
                        R.string.diagnose_analytics_section,
                        name,
                        metrics.statements,
                        metrics.calls,
                        metrics.loops
                    )
                )
            }
            appendLine()

            val memory = analytics.memory
            appendLine(context.getString(R.string.diagnose_memory_title))
            appendLine(
                context.getString(
                    R.string.diagnose_memory_buffers,
                    memory.samplesBlock,
                    memory.channels,
                    memory.bytesPerSample,
                    formatBytes(memory.totalBytes)
                )
            )
            appendLine(context.getString(R.string.diagnose_memory_sample_rate, report.sampleRate))
            append(context.getString(R.string.diagnose_memory_note))
        }.trimEnd()
    }

    private fun StringBuilder.appendIssue(context: Context, issue: EelScriptAnalyzer.Issue) {
        val text = if (issue.line > 0) {
            context.getString(R.string.diagnose_issue_line, issue.line, issue.section, issue.message)
        } else {
            context.getString(R.string.diagnose_issue_script, issue.section, issue.message)
        }
        append("• ").appendLine(text)
    }

    private fun formatBytes(bytes: Long): String {
        if (bytes < 1024)
            return "$bytes B"
        return String.format(Locale.getDefault(), "%.1f KiB", bytes / 1024.0)
    }
}
