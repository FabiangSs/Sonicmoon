package me.timschneeberger.rootlessjamesdsp.liveprog

import java.util.Locale

/**
 * Static check of a LiveProg script.
 *
 * It reads the text only. No EEL code is compiled or run, so the editor can
 * show the report before the script reaches the audio thread.
 *
 * The checks follow the engine in liveprogWrapper.c:
 * - the engine reads the sections @init, @slider, @block, @sample and @serialize;
 *   every other @section is ignored.
 * - a script without @init or without @sample is rejected.
 * - a declaration above slider8 is not a slider.
 */
object EelScriptAnalyzer {

    enum class Severity { ERROR, WARNING }

    /** READY: no problem. WITH_WARNINGS: runs, but look at the list. BLOCKED: do not run. */
    enum class Status { READY, WITH_WARNINGS, BLOCKED }

    const val DEFAULT_SAMPLE_RATE = 48000
    const val DEFAULT_CHANNELS = 2
    const val DEFAULT_SAMPLES_BLOCK = 512

    private val sectionsTheEngineRuns = setOf("init", "slider", "block", "sample", "serialize")

    private val sectionRegex = Regex("""^\s*@([A-Za-z0-9_]+)""")
    private val sliderNumberRegex = Regex("""^\s*slider\s*(\d+)\s*:""")
    private val divisionByZeroRegex = Regex("""/\s*0+(?:\.0*)?(?![.\d])""")
    private val divisionByVariableRegex = Regex("""/\s*[A-Za-z_][A-Za-z0-9_]*""")
    private val riskyArgumentRegex = Regex("""\b(log|log10|log2|sqrt)\s*\(""")
    private val loopRegex = Regex("""\b(loop|while)\s*\(""")
    private val loopCountRegex = Regex("""\bloop\s*\(\s*(\d+)""")
    private val whileRegex = Regex("""\bwhile\s*\(""")
    private val callRegex = Regex("""\b[A-Za-z_][A-Za-z0-9_]*\s*\(""")
    private val heavyFunctionRegex =
        Regex("""\b(sin|cos|tan|asin|acos|atan|atan2|exp|pow|tanh|log|log10|sqrt)\s*\(""")
    private val stereoWriteRegex = Regex("""\bspl1\s*=""")
    private val monoWriteRegex = Regex("""\bspl0\s*=""")

    data class Issue(
        val severity: Severity,
        val section: String,
        val line: Int,
        val message: String
    )

    /** Counts of one engine section. A statement is one line with code. */
    data class SectionMetrics(
        var statements: Int = 0,
        var calls: Int = 0,
        var loops: Int = 0
    )

    /** First estimate of the sample buffers the engine keeps for one block. */
    data class BlockMemoryEstimate(
        val samplesBlock: Int,
        val channels: Int,
        val bytesPerSample: Int = 4
    ) {
        val inputBytes: Long = samplesBlock.toLong() * channels * bytesPerSample
        val outputBytes: Long = inputBytes
        val totalBytes: Long = inputBytes + outputBytes
    }

    data class Analytics(
        val profile: String,
        val sections: List<Pair<String, SectionMetrics>>,
        val statements: Int,
        val calls: Int,
        val loops: Int,
        val sliders: Int,
        val memory: BlockMemoryEstimate
    )

    class Report(
        val issues: List<Issue>,
        val analytics: Analytics,
        val sampleRate: Int,
        val channels: Int,
        val samplesBlock: Int
    ) {
        val errors: List<Issue> = issues.filter { it.severity == Severity.ERROR }
        val warnings: List<Issue> = issues.filter { it.severity == Severity.WARNING }

        val errorCount: Int get() = errors.size
        val warningCount: Int get() = warnings.size

        val status: Status = when {
            errorCount > 0 -> Status.BLOCKED
            warningCount > 0 -> Status.WITH_WARNINGS
            else -> Status.READY
        }

        val canRun: Boolean get() = status != Status.BLOCKED
    }

    fun analyze(
        script: String,
        sampleRate: Int = DEFAULT_SAMPLE_RATE,
        channels: Int = DEFAULT_CHANNELS,
        samplesBlock: Int = DEFAULT_SAMPLES_BLOCK
    ): Report {
        val issues = ArrayList<Issue>()

        /* Comments and strings become spaces. Every newline stays, so the
         * line numbers of the report match the editor. */
        val cleaned = sanitize(script)
        val lines = cleaned.text.lines()

        for (line in cleaned.unclosedQuoteLines) {
            issues.add(Issue(Severity.WARNING, "script", line,
                "la comilla no se cierra en esta línea"))
        }

        val lineSections = ArrayList<String>(lines.size)
        val declaredAt = HashMap<String, Int>()

        var current = "preamble"
        for ((index, raw) in lines.withIndex()) {
            val lineNumber = index + 1
            val header = sectionRegex.find(raw)
            if (header != null) {
                val name = header.groupValues[1].lowercase(Locale.ROOT)
                current = name
                val first = declaredAt[name]
                if (first == null) {
                    declaredAt[name] = lineNumber
                    if (name !in sectionsTheEngineRuns) {
                        issues.add(Issue(Severity.WARNING, name, lineNumber,
                            "el motor no ejecuta @$name; su código nunca corre"))
                    }
                } else {
                    issues.add(Issue(Severity.WARNING, name, lineNumber,
                        "@$name aparece otra vez (primera en la línea $first); solo corre la última"))
                }
            }
            lineSections.add(current)
        }

        if (!declaredAt.containsKey("init"))
            issues.add(Issue(Severity.ERROR, "init", 0,
                "falta la sección @init; el motor rechaza el script"))
        if (!declaredAt.containsKey("sample"))
            issues.add(Issue(Severity.ERROR, "sample", 0,
                "falta la sección @sample; el motor rechaza el script"))

        val metrics = LinkedHashMap<String, SectionMetrics>()
        sectionsTheEngineRuns.sorted().forEach { metrics[it] = SectionMetrics() }

        val closers = ArrayDeque<Pair<Char, Int>>()
        val sliderLines = HashMap<Int, Int>()
        val divisionWarned = HashSet<String>()
        var cpuPoints = 0
        var loopCount = 0
        var sampleText = StringBuilder()

        for ((index, raw) in lines.withIndex()) {
            val lineNumber = index + 1
            val section = lineSections[index]
            if (sectionRegex.find(raw) != null)
                continue

            val text = raw.trim()
            if (text.isEmpty())
                continue

            /* A slider declaration is a setting, not code: its label may hold
             * brackets that must not count for the balance check. */
            val sliderNumber = sliderNumberRegex.find(text)
            if (sliderNumber != null) {
                val sliderIndex = sliderNumber.groupValues[1].toIntOrNull() ?: -1
                if (sliderIndex < 1 || sliderIndex > EelSliderProperty.MAX_SLIDERS) {
                    issues.add(Issue(Severity.ERROR, section, lineNumber,
                        "slider$sliderIndex está fuera del rango 1..${EelSliderProperty.MAX_SLIDERS}; nunca es un slider"))
                } else {
                    val firstIndexAt = sliderLines[sliderIndex]
                    if (firstIndexAt != null) {
                        issues.add(Issue(Severity.WARNING, section, lineNumber,
                            "slider$sliderIndex aparece otra vez (primera en la línea $firstIndexAt)"))
                    } else {
                        sliderLines[sliderIndex] = lineNumber
                    }
                    checkSlider(text, sliderIndex, section, lineNumber, issues)
                }
                continue
            }

            if (section in metrics) {
                val m = metrics.getValue(section)
                m.statements++
                m.calls += callRegex.findAll(text).count()
                m.loops += loopRegex.findAll(text).count()
            }
            if (section == "sample")
                sampleText.append(text).append('\n')

            var i = 0
            while (i < text.length) {
                val ch = text[i]
                if (ch == '(' || ch == '[' || ch == '{') {
                    closers.addLast(ch to lineNumber)
                } else if (ch == ')' || ch == ']' || ch == '}') {
                    val open = closers.removeLastOrNull()
                    if (open == null) {
                        issues.add(Issue(Severity.ERROR, section, lineNumber,
                            "hay un cierre '${ch}' sin apertura"))
                    } else if (!isPair(open.first, ch)) {
                        issues.add(Issue(Severity.ERROR, section, lineNumber,
                            "el cierre '${ch}' no coincide con la apertura '${open.first}' de la línea ${open.second}"))
                    }
                }
                i++
            }

            if ("=+-*/,(<&|".contains(text.last())) {
                issues.add(Issue(Severity.WARNING, section, lineNumber,
                    "la línea termina con '${text.last()}'; puede estar incompleta"))
            }

            if (section == "sample" || section == "slider") {
                if (divisionByZeroRegex.containsMatchIn(text)) {
                    issues.add(Issue(Severity.ERROR, section, lineNumber, "división por cero"))
                } else if (divisionByVariableRegex.containsMatchIn(text) && divisionWarned.add(section)) {
                    issues.add(Issue(Severity.WARNING, section, lineNumber,
                        "el divisor puede ser 0; protégelo antes de dividir"))
                }

                val risky = riskyArgumentRegex.find(text)
                if (risky != null) {
                    val rest = text.substring(risky.range.last + 1).trimStart()
                    val literal = Regex("""^\d+(?:\.\d*)?""").find(rest)?.value?.toFloatOrNull()
                    if (literal == null || literal <= 0f) {
                        issues.add(Issue(Severity.WARNING, section, lineNumber,
                            "${risky.groupValues[1]}() puede recibir 0 o un valor negativo; protégelo"))
                    }
                }
            }

            if (section == "sample") {
                cpuPoints += heavyFunctionRegex.findAll(text).count() * 2

                val loops = loopRegex.findAll(text).count()
                if (loops > 0) {
                    loopCount += loops
                    cpuPoints += loops * 4
                }

                if (whileRegex.containsMatchIn(text)) {
                    issues.add(Issue(Severity.WARNING, section, lineNumber,
                        "hay un while en @sample; si no termina, el hilo de audio se detiene"))
                }

                loopCountRegex.findAll(text).forEach { match ->
                    val count = match.groupValues[1].toIntOrNull() ?: 0
                    if (count > 256) {
                        issues.add(Issue(Severity.WARNING, section, lineNumber,
                            "el bucle corre $count veces por cada muestra"))
                    }
                }
            }
        }

        if (closers.isNotEmpty()) {
            val (open, line) = closers.first()
            issues.add(Issue(Severity.ERROR, lineSections[line - 1], line,
                "${closers.size} apertura(s) '${open}' sin cierre"))
        }

        if (cpuPoints >= 8) {
            issues.add(Issue(Severity.WARNING, "sample", 0,
                "@sample cuesta unos $cpuPoints puntos; un teléfono puede cortar el audio"))
        }
        if (loopCount > 1) {
            issues.add(Issue(Severity.WARNING, "sample", 0,
                "$loopCount bucles dentro de @sample; deja como máximo uno"))
        }

        val totalStatements = metrics.values.sumOf { it.statements }
        val totalCalls = metrics.values.sumOf { it.calls }
        val totalLoops = metrics.values.sumOf { it.loops }

        val analytics = Analytics(
            profile = inferProfile(sampleText.toString()),
            sections = metrics.map { it.key to it.value },
            statements = totalStatements,
            calls = totalCalls,
            loops = totalLoops,
            sliders = sliderLines.size,
            memory = BlockMemoryEstimate(samplesBlock, channels)
        )

        val sorted = issues.distinct().sortedWith(compareBy<Issue>({ it.severity.ordinal }, { it.line }))
        return Report(sorted, analytics, sampleRate, channels, samplesBlock)
    }

    private fun inferProfile(sampleCode: String): String {
        return when {
            stereoWriteRegex.containsMatchIn(sampleCode) && monoWriteRegex.containsMatchIn(sampleCode) ->
                "estéreo (escribe spl0 y spl1)"
            monoWriteRegex.containsMatchIn(sampleCode) ->
                "mono (escribe solo spl0)"
            else ->
                "sin escritura en @sample"
        }
    }

    private fun isPair(open: Char, close: Char): Boolean {
        return (open == '(' && close == ')') ||
            (open == '[' && close == ']') ||
            (open == '{' && close == '}')
    }

    private fun checkSlider(
        line: String,
        index: Int,
        section: String,
        lineNumber: Int,
        issues: MutableList<Issue>
    ) {
        val match = EelSliderProperty.definitionRegex.matchEntire(line)
        if (match == null) {
            issues.add(Issue(Severity.ERROR, section, lineNumber,
                "no se puede leer slider$index; revisa el número y la parte <min,max,step>"))
            return
        }

        val groups = match.groups
        val start = groups["def"]?.value?.takeIf { it.isNotBlank() }?.toFloatOrNull()
        val min = groups["min"]?.value?.takeIf { it.isNotBlank() }?.toFloatOrNull()
        val max = groups["max"]?.value?.takeIf { it.isNotBlank() }?.toFloatOrNull()
        val step = groups["step"]?.value?.takeIf { it.isNotBlank() }?.toFloatOrNull()

        if (min != null && max != null) {
            if (min >= max) {
                issues.add(Issue(Severity.ERROR, section, lineNumber,
                    "slider$index tiene min $min y max $max; min debe ser menor que max"))
            } else {
                if (start != null && (start < min || start > max)) {
                    issues.add(Issue(Severity.WARNING, section, lineNumber,
                        "slider$index empieza en $start, fuera de $min..$max"))
                }
                if (step != null && step > (max - min)) {
                    issues.add(Issue(Severity.WARNING, section, lineNumber,
                        "slider$index tiene un paso mayor que su rango"))
                }
            }
        }

        if (step != null && step <= 0f) {
            issues.add(Issue(Severity.WARNING, section, lineNumber,
                "slider$index tiene paso $step; debe ser positivo"))
        }
    }

    private data class Cleaned(val text: String, val unclosedQuoteLines: List<Int>)

    /**
     * Replaces comments and string contents with spaces. Newlines stay in
     * place, so a reported line number matches the original script.
     */
    private fun sanitize(script: String): Cleaned {
        val out = StringBuilder(script.length)
        val unclosed = ArrayList<Int>()
        var inBlockComment = false
        var inLineComment = false
        var quote = '\u0000'
        var line = 1
        var i = 0

        while (i < script.length) {
            val ch = script[i]
            val next = script.getOrNull(i + 1)

            if (ch == '\n') {
                if (quote != '\u0000') {
                    unclosed.add(line)
                    quote = '\u0000'
                }
                inLineComment = false
                line++
                out.append('\n')
                i++
                continue
            }
            if (inBlockComment) {
                if (ch == '*' && next == '/') {
                    out.append("  ")
                    i += 2
                    inBlockComment = false
                } else {
                    out.append(' ')
                    i++
                }
                continue
            }
            if (inLineComment) {
                out.append(' ')
                i++
                continue
            }
            if (quote != '\u0000') {
                if (ch == '\\' && next != null) {
                    out.append("  ")
                    i += 2
                } else if (ch == quote) {
                    quote = '\u0000'
                    out.append(' ')
                    i++
                } else {
                    out.append(' ')
                    i++
                }
                continue
            }
            if (ch == '/' && next == '/') {
                inLineComment = true
                out.append("  ")
                i += 2
                continue
            }
            if (ch == '/' && next == '*') {
                inBlockComment = true
                out.append("  ")
                i += 2
                continue
            }
            if (ch == '"' || ch == '\'') {
                quote = ch
                out.append(' ')
                i++
                continue
            }
            out.append(ch)
            i++
        }

        if (quote != '\u0000')
            unclosed.add(line)

        return Cleaned(out.toString(), unclosed)
    }
}
