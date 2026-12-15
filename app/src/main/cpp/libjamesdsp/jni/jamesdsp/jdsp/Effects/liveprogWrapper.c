void NSEEL_HOSTSTUB_EnterMutex() { }
void NSEEL_HOSTSTUB_LeaveMutex() { }
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "../jdsp_header.h"

/* Sections of a script, in the order JSFX uses them. */
enum
{
	SEC_NONE = 0,
	SEC_INIT,
	SEC_SLIDER,
	SEC_BLOCK,
	SEC_SAMPLE,
	SEC_SERIALIZE,
	SEC_IGNORED,
	SEC_COUNT
};

typedef struct
{
	char *text;
	size_t len;
	size_t cap;
} EelBuf;

/* Sonicmoon DSP extensions. Defined in @init with COMMONFUNCS, so @block and
 * @sample can call them. All names start with a normal letter: they are part
 * of the public script API. */
static const char eelLibrary[] =
	"// Sonicmoon EEL extensions (available in every section)\n"
	"function _pade(t) ( t * (27.0 + t * t) / (27.0 + 9.0 * t * t); );\n"
	"function safe_tanh(x) ( _pade(min(max(x, -4.0), 4.0)); );\n"
	"function smooth_param(cur target ms)\n"
	"(\n"
	"  ms = max(ms, 0.01);\n"
	"  cur + (target - cur) * exp(-1.0 / (ms * 0.001 * srate));\n"
	");\n"
	"function denorm_guard(x) ( abs(x) < 1.0e-20 ? 0.0 : x; );\n"
	"function lerp(a b t) ( a + (b - a) * t; );\n"
	"function db2lin(db) ( exp(0.11512925 * db); );\n"
	"function lin2db(x) ( 8.6858896 * log(max(abs(x), 1.0e-12)); );\n"
	"function adaa(x) local(m)\n"
	"(\n"
	"  m = (_adaa_x + x) * 0.5;\n"
	"  _adaa_x = x;\n"
	"  (_pade(min(max(m, -4.0), 4.0)) + _pade(min(max(x, -4.0), 4.0))) * 0.5;\n"
	");\n"
	"function true_peak(x) local(a b)\n"
	"(\n"
	"  _tp3 = _tp2; _tp2 = _tp1; _tp1 = _tp0; _tp0 = x;\n"
	"  a = abs(x);\n"
	"  b = -0.0625 * _tp3 + 0.5625 * _tp2 + 0.5625 * _tp1 - 0.0625 * _tp0;\n"
	"  a = max(a, abs(b));\n"
	"  b = -0.0703125 * _tp3 + 0.8671875 * _tp2 + 0.2265625 * _tp1 - 0.0234375 * _tp0;\n"
	"  a = max(a, abs(b));\n"
	"  b = -0.0234375 * _tp3 + 0.2265625 * _tp2 + 0.8671875 * _tp1 - 0.0703125 * _tp0;\n"
	"  max(a, abs(b));\n"
	");\n"
	"// one-pole low pass with state in the caller's variable\n"
	"function onepole_lp(state x hz)\n"
	"(\n"
	"  hz = min(max(hz, 1.0), srate * 0.49);\n"
	"  state = state + (x - state) * (1.0 - exp(-6.2831853 * hz / srate));\n"
	"  state;\n"
	");\n";

static int bufAppend(EelBuf *b, const char *s, size_t n)
{
	if (!n)
		return 1;
	if (b->len + n + 1 > b->cap)
	{
		size_t cap = b->cap ? b->cap : 256;
		while (cap < b->len + n + 1)
			cap *= 2;
		char *p = (char *)realloc(b->text, cap);
		if (!p)
			return 0;
		b->text = p;
		b->cap = cap;
	}
	memcpy(b->text + b->len, s, n);
	b->len += n;
	b->text[b->len] = 0;
	return 1;
}

static void bufFree(EelBuf *b)
{
	if (b->text)
		free(b->text);
	b->text = 0;
	b->len = 0;
	b->cap = 0;
}

static int isNameChar(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		(c >= '0' && c <= '9') || c == '_';
}

/* Returns the section id of a line that starts with '@'. */
static int sectionId(const char *line, size_t len)
{
	size_t i = 0;
	while (i < len && (line[i] == ' ' || line[i] == '\t'))
		i++;
	if (i >= len || line[i] != '@')
		return SEC_NONE;
	i++;
	size_t start = i;
	while (i < len && isNameChar(line[i]))
		i++;
	size_t n = i - start;
	if (i < len && isNameChar(line[i]))
		return SEC_IGNORED;
	if (n == 4 && !strncmp(line + start, "init", 4))
		return SEC_INIT;
	if (n == 6 && !strncmp(line + start, "slider", 6))
		return SEC_SLIDER;
	if (n == 5 && !strncmp(line + start, "block", 5))
		return SEC_BLOCK;
	if (n == 6 && !strncmp(line + start, "sample", 6))
		return SEC_SAMPLE;
	if (n == 9 && !strncmp(line + start, "serialize", 9))
		return SEC_SERIALIZE;
	return SEC_IGNORED;
}

/* Copies a slider label and drops the spaces at both ends. */
static void copyLabel(char *dst, size_t cap, const char *src, size_t len)
{
	size_t n;
	while (len && (*src == ' ' || *src == '\t'))
	{
		src++;
		len--;
	}
	while (len && (src[len - 1] == ' ' || src[len - 1] == '\t' || src[len - 1] == '\r'))
		len--;
	n = len < cap - 1 ? len : cap - 1;
	memcpy(dst, src, n);
	dst[n] = 0;
}

/* Slider values travel between the UI thread and the audio thread. The plain
 * __atomic_load_n/__atomic_store_n forms take integer types only, so these two
 * helpers use the generic forms, which stay lock free for a 4-byte float. */
static void sliderStore(float *slot, float value)
{
	__atomic_store(slot, &value, __ATOMIC_RELEASE);
}

static float sliderLoad(const float *slot)
{
	float value;
	__atomic_load(slot, &value, __ATOMIC_ACQUIRE);
	return value;
}

/* Parses a JSFX style declaration: slider3:0.5<0,1>gain
 * The line is NUL terminated. The range and the label are optional. */
static int parseSliderLine(const char *line, size_t len, int *index, float *value,
	float *min, float *max, int *hasRange, char *label, size_t labelCap)
{
	size_t i = 0;
	size_t j;
	char *end = 0;
	int idx;
	const char *lt;
	*hasRange = 0;
	*min = 0.0f;
	*max = 1.0f;
	label[0] = 0;
	while (i < len && (line[i] == ' ' || line[i] == '\t'))
		i++;
	/* The shortest form is "slider1:0". */
	if (i >= len || len - i < 9)
		return 0;
	if (strncmp(line + i, "slider", 6))
		return 0;
	j = i + 6;
	if (line[j] < '1' || line[j] > '9')
		return 0;
	idx = line[j] - '0';
	j++;
	if (j < len && line[j] >= '0' && line[j] <= '9')
	{
		idx = idx * 10 + (line[j] - '0');
		j++;
	}
	if (j >= len || line[j] != ':')
		return 0;
	*index = idx;
	const char *p = line + j + 1;
	*value = (float)strtod(p, &end);
	if (end == p)
	{
		/* No default value: start at zero. */
		*value = 0.0f;
		end = (char *)p;
	}
	lt = strchr(p, '<');
	if (lt)
	{
		char *n1 = 0;
		char *n2 = 0;
		float lo = (float)strtod(lt + 1, &n1);
		if (n1 && n1 != lt + 1 && *n1 == ',')
		{
			float hi = (float)strtod(n1 + 1, &n2);
			if (n2 && n2 != n1 + 1)
			{
				*min = lo < hi ? lo : hi;
				*max = lo < hi ? hi : lo;
				*hasRange = *min < *max;
				const char *gt = strchr(n2, '>');
				if (gt)
					copyLabel(label, labelCap, gt + 1, strlen(gt + 1));
				return 1;
			}
		}
	}
	/* No range: a free label may follow the value. */
	if (*end)
		copyLabel(label, labelCap, end, strlen(end));
	return 1;
}

static void registerVars(JamesDSPLib *jdsp)
{
	LiveProg *pg = &jdsp->eel;
	int i;
	char name[16];
	pg->vmFs = NSEEL_VM_regvar(pg->vm, "srate");
	if (pg->vmFs)
		*pg->vmFs = jdsp->fs;
	pg->samplesBlock = NSEEL_VM_regvar(pg->vm, "samplesblock");
	if (pg->samplesBlock)
		*pg->samplesBlock = (float)jdsp->blockSize;
	pg->input1 = NSEEL_VM_regvar(pg->vm, "spl0");
	pg->input2 = NSEEL_VM_regvar(pg->vm, "spl1");
	/* JSFX style shared registers, reg00...reg99. */
	for (i = 0; i < LIVEPROG_REGS; i++)
	{
		snprintf(name, sizeof(name), "reg%02d", i);
		NSEEL_VM_regvar(pg->vm, name);
	}
	for (i = 0; i < LIVEPROG_SLIDERS; i++)
	{
		snprintf(name, sizeof(name), "slider%d", i + 1);
		pg->slider[i] = NSEEL_VM_regvar(pg->vm, name);
		if (pg->slider[i])
			*pg->slider[i] = pg->sliderDefault[i];
	}
}

void LiveProgConstructor(JamesDSPLib *jdsp)
{
	LiveProg *pg = &jdsp->eel;
	int i;
	memset(pg, 0, sizeof(LiveProg));
	pg->active = 1;
	pg->compileSucessfully = 0;
	for (i = 0; i < LIVEPROG_SLIDERS; i++)
		pg->sliderIndex[i] = i + 1;
	pg->vm = NSEEL_VM_alloc();
	registerVars(jdsp);
}

void LiveProgDestructor(JamesDSPLib *jdsp)
{
	LiveProg *pg = &jdsp->eel;
	if (pg->vm)
	{
		if (pg->codehandleInit)
			NSEEL_code_free(pg->codehandleInit);
		if (pg->codehandleProcess)
			NSEEL_code_free(pg->codehandleProcess);
		if (pg->codehandleSlider)
			NSEEL_code_free(pg->codehandleSlider);
		if (pg->codehandleBlock)
			NSEEL_code_free(pg->codehandleBlock);
		NSEEL_VM_free(pg->vm);
	}
	pg->codehandleInit = 0;
	pg->codehandleProcess = 0;
	pg->codehandleSlider = 0;
	pg->codehandleBlock = 0;
	pg->vm = 0;
}

void LiveProgEnable(JamesDSPLib *jdsp)
{
	if (jdsp->eel.vmFs)
		*jdsp->eel.vmFs = jdsp->fs;
	jdsp->liveprogEnabled = 1;
}

void LiveProgDisable(JamesDSPLib *jdsp)
{
	jdsp->liveprogEnabled = 0;
}

/* The host calls this when the engine sample rate changes. The @slider section
 * reruns, which is how a script recalculates its coefficients. */
void LiveProgNotifySampleRate(JamesDSPLib *jdsp)
{
	LiveProg *pg = &jdsp->eel;
	if (!pg->vm)
		return;
	if (pg->vmFs)
		*pg->vmFs = jdsp->fs;
	/* A rate change reruns @slider with the values it already has. */
	__atomic_add_fetch(&pg->sliderVersion, 1, __ATOMIC_ACQ_REL);
}

/* Pushes a new value into sliderN. The value is applied on the audio thread at
 * the next block, so no EEL code ever runs on the caller thread. */
int LiveProgSetSlider(JamesDSPLib *jdsp, int index, float value)
{
	LiveProg *pg = &jdsp->eel;
	if (!pg->vm || index < 1 || index > LIVEPROG_SLIDERS)
		return 0;
	/* Stay inside the declared range, so a bad value cannot break a script. */
	if (pg->sliderHasRange[index - 1])
	{
		if (value < pg->sliderMin[index - 1])
			value = pg->sliderMin[index - 1];
		if (value > pg->sliderMax[index - 1])
			value = pg->sliderMax[index - 1];
	}
	/* Publish the value first, then the version. The audio thread loads the
	 * version and then the values, so it never sees a half-written change. */
	sliderStore(&pg->sliderPending[index - 1], value);
	__atomic_add_fetch(&pg->sliderVersion, 1, __ATOMIC_ACQ_REL);
	return 1;
}

float LiveProgGetSlider(JamesDSPLib *jdsp, int index)
{
	LiveProg *pg = &jdsp->eel;
	if (!pg->vm || index < 1 || index > LIVEPROG_SLIDERS)
		return 0.0f;
	/* A queued value wins until the audio thread applies it. */
	if (__atomic_load_n(&pg->sliderVersion, __ATOMIC_ACQUIRE) !=
		__atomic_load_n(&pg->sliderAppliedVersion, __ATOMIC_ACQUIRE))
		return sliderLoad(&pg->sliderPending[index - 1]);
	if (pg->slider[index - 1])
		return *pg->slider[index - 1];
	return sliderLoad(&pg->sliderPending[index - 1]);
}

/* Returns 1 while the script declares the slider. min/max/label give the
 * declaration, or 0..1 and an empty label when the script has no range. */
int LiveProgGetSliderInfo(JamesDSPLib *jdsp, int index, float *min, float *max, const char **label)
{
	LiveProg *pg = &jdsp->eel;
	if (!pg->vm || index < 1 || index > LIVEPROG_SLIDERS)
		return 0;
	if (min)
		*min = pg->sliderMin[index - 1];
	if (max)
		*max = pg->sliderMax[index - 1];
	if (label)
		*label = pg->sliderLabel[index - 1];
	return pg->sliderDeclared[index - 1];
}

/* The common function list is left alone here: @slider, @block and @sample
 * must still see the functions that @init compiled. */
static NSEEL_CODEHANDLE compileSection(LiveProg *pg, const EelBuf *b, int flags)
{
	if (!b->text || b->len == 0)
		return 0;
	return NSEEL_code_compile_ex(pg->vm, b->text, 0, flags);
}

/* Compiles the four sections that were found in the script. */
static int loadSections(JamesDSPLib *jdsp, EelBuf *sec)
{
	LiveProg *pg = &jdsp->eel;
	int i;
	pg->compileSucessfully = 0;
	compileContext *ctx = (compileContext *)pg->vm;
	NSEEL_VM_freevars(pg->vm);
	NSEEL_init_memRegion(pg->vm);
	memset(ctx->ram_state, 0, sizeof(ctx->ram_state));
	registerVars(jdsp);
	/* Free the sections that use the common functions before @init. */
	if (pg->codehandleProcess)
	{
		NSEEL_code_free(pg->codehandleProcess);
		pg->codehandleProcess = 0;
	}
	if (pg->codehandleSlider)
	{
		NSEEL_code_free(pg->codehandleSlider);
		pg->codehandleSlider = 0;
	}
	if (pg->codehandleBlock)
	{
		NSEEL_code_free(pg->codehandleBlock);
		pg->codehandleBlock = 0;
	}
	if (pg->codehandleInit)
	{
		NSEEL_code_free(pg->codehandleInit);
		pg->codehandleInit = 0;
	}
	/* Re-apply the current slider values, so a recompile keeps what the user
	 * set. A slider that is no longer declared goes back to zero. The loop
	 * repeats when a new value arrives during the copy, so no update is lost. */
	int version;
	do
	{
		version = __atomic_load_n(&pg->sliderVersion, __ATOMIC_ACQUIRE);
		for (i = 0; i < LIVEPROG_SLIDERS; i++)
			if (pg->slider[i])
				*pg->slider[i] = pg->sliderDeclared[i]
					? sliderLoad(&pg->sliderPending[i]) : 0.0f;
	} while (version != __atomic_load_n(&pg->sliderVersion, __ATOMIC_ACQUIRE));
	if (sec[SEC_SAMPLE].len == 0)
		return -2;
	pg->codehandleInit = compileSection(pg, &sec[SEC_INIT],
		NSEEL_CODE_COMPILE_FLAG_COMMONFUNCS | NSEEL_CODE_COMPILE_FLAG_COMMONFUNCS_RESET);
	if (!pg->codehandleInit)
		return -1;
	NSEEL_code_execute(pg->codehandleInit);
	if (sec[SEC_SLIDER].len)
	{
		pg->codehandleSlider = compileSection(pg, &sec[SEC_SLIDER], 0);
		if (!pg->codehandleSlider)
			return -5;
		NSEEL_code_execute(pg->codehandleSlider);
	}
	if (sec[SEC_BLOCK].len)
	{
		pg->codehandleBlock = compileSection(pg, &sec[SEC_BLOCK], 0);
		if (!pg->codehandleBlock)
			return -4;
	}
	pg->codehandleProcess = compileSection(pg, &sec[SEC_SAMPLE], 0);
	if (!pg->codehandleProcess)
		return -3;
	pg->compileSucessfully = 1;
	/* @slider ran above with these values, so the next block does not rerun it. */
	__atomic_store_n(&pg->sliderAppliedVersion, version, __ATOMIC_RELEASE);
	return 1;
}

const char* checkErrorCode(int errCode)
{
	switch (errCode)
	{
	case 0:
		return "@init section not found";
	case -1:
		return "Syntax error at @init section";
	case -2:
		return "@sample section not found";
	case -3:
		return "Syntax error at @sample section";
	case -4:
		return "Syntax error at @block section";
	case -5:
		return "Syntax error at @slider section";
	default:
		return "No syntax errors detected";
	}
}

/* Splits the script into sections and reads the slider declarations. */
static int parseScript(JamesDSPLib *jdsp, const char *code)
{
	LiveProg *pg = &jdsp->eel;
	EelBuf sec[SEC_COUNT];
	char *work = 0;
	char *line;
	int current = SEC_NONE;
	int i;
	int result = 1;
	int seen[LIVEPROG_SLIDERS];
	memset(sec, 0, sizeof(sec));
	memset(seen, 0, sizeof(seen));
	work = (char *)malloc(strlen(code) + 1);
	if (!work)
		return -1;
	strcpy(work, code);
	line = work;
	while (*line)
	{
		char *eol = strchr(line, '\n');
		size_t len;
		if (eol)
		{
			len = (size_t)(eol - line);
			*eol = 0;
		}
		else
			len = strlen(line);
		int id = sectionId(line, len);
		if (id != SEC_NONE)
		{
			current = id;
			/* The header line itself is not code. */
			if (eol)
				*eol = '\n';
			if (!eol)
				break;
			line = eol + 1;
			continue;
		}
		int sliderIndex = 0;
		float sliderValue = 0.0f;
		float sliderMin = 0.0f;
		float sliderMax = 1.0f;
		int sliderHasRange = 0;
		char sliderLabel[LIVEPROG_SLIDER_LABEL] = {0};
		if (parseSliderLine(line, len, &sliderIndex, &sliderValue, &sliderMin, &sliderMax,
			&sliderHasRange, sliderLabel, sizeof(sliderLabel)))
		{
			if (sliderIndex >= 1 && sliderIndex <= LIVEPROG_SLIDERS)
			{
				int slot = sliderIndex - 1;
				/* Keep the live value while the declared default does not change. */
				if (!pg->sliderDeclared[slot] || pg->sliderDefault[slot] != sliderValue)
					sliderStore(&pg->sliderPending[slot], sliderValue);
				pg->sliderDefault[slot] = sliderValue;
				pg->sliderDeclared[slot] = 1;
				pg->sliderMin[slot] = sliderMin;
				pg->sliderMax[slot] = sliderMax;
				pg->sliderHasRange[slot] = sliderHasRange;
				memcpy(pg->sliderLabel[slot], sliderLabel, sizeof(pg->sliderLabel[slot]));
				seen[slot] = 1;
			}
		}
		else if (current != SEC_NONE && current != SEC_IGNORED && current != SEC_SERIALIZE)
		{
			if (!bufAppend(&sec[current], line, len) || !bufAppend(&sec[current], "\n", 1))
			{
				result = -1;
				break;
			}
		}
		if (!eol)
			break;
		*eol = '\n';
		line = eol + 1;
	}
	/* A slider that the new text does not declare goes back to zero. */
	for (i = 0; i < LIVEPROG_SLIDERS; i++)
		if (!seen[i])
			pg->sliderDeclared[i] = 0;
	if (result == 1)
	{
		/* The extension library always comes first so every section can use it. */
		EelBuf initSrc;
		memset(&initSrc, 0, sizeof(initSrc));
		if (!bufAppend(&initSrc, eelLibrary, sizeof(eelLibrary) - 1) ||
			!bufAppend(&initSrc, sec[SEC_INIT].text, sec[SEC_INIT].len))
		{
			result = -1;
		}
		else
		{
			bufFree(&sec[SEC_INIT]);
			sec[SEC_INIT] = initSrc;
			memset(&initSrc, 0, sizeof(initSrc));
			result = loadSections(jdsp, sec);
		}
		bufFree(&initSrc);
	}
	for (i = 0; i < SEC_COUNT; i++)
		bufFree(&sec[i]);
	free(work);
	return result;
}

int LiveProgStringParser(JamesDSPLib *jdsp, char *eelCode)
{
	int result;
	if (!jdsp->eel.vm)
		return -1;
	/* Compiling replaces the EEL VM state that the audio thread executes. Stop
	 * the audio thread from entering on an atomic gate and wait until it leaves,
	 * so the audio path itself never takes a mutex. */
	jdsp_lock(jdsp);
	__atomic_store_n(&jdsp->eelUpdating, 1, __ATOMIC_RELEASE);
	while (__atomic_load_n(&jdsp->eelInProcess, __ATOMIC_ACQUIRE) != 0)
	{
		struct timespec req;
		req.tv_sec = 0;
		req.tv_nsec = 500000; /* 0.5 ms */
		nanosleep(&req, NULL);
	}
	result = parseScript(jdsp, eelCode);
	__atomic_store_n(&jdsp->eelUpdating, 0, __ATOMIC_RELEASE);
	jdsp_unlock(jdsp);
	return result;
}

void LiveProgProcess(JamesDSPLib *jdsp, size_t n)
{
	LiveProg *eel = &jdsp->eel;
	size_t i;
	/* Lock-free handshake with the compiler thread. */
	if (__atomic_load_n(&jdsp->eelUpdating, __ATOMIC_ACQUIRE))
		return;
	__atomic_add_fetch(&jdsp->eelInProcess, 1, __ATOMIC_ACQ_REL);
	if (__atomic_load_n(&jdsp->eelUpdating, __ATOMIC_ACQUIRE))
	{
		__atomic_sub_fetch(&jdsp->eelInProcess, 1, __ATOMIC_ACQ_REL);
		return;
	}
	if (eel->compileSucessfully && __atomic_load_n(&eel->active, __ATOMIC_RELAXED))
	{
		/* Apply queued slider values once per block. Reading the counter first
		 * and the values after it means a change that arrives during this block
		 * bumps the counter again and is applied in the next block. */
		int sliderVersion = __atomic_load_n(&eel->sliderVersion, __ATOMIC_ACQUIRE);
		if (sliderVersion != eel->sliderAppliedVersion)
		{
			for (i = 0; i < LIVEPROG_SLIDERS; i++)
				if (eel->slider[i])
					*eel->slider[i] = sliderLoad(&eel->sliderPending[i]);
			eel->sliderAppliedVersion = sliderVersion;
			if (eel->codehandleSlider)
				NSEEL_code_execute(eel->codehandleSlider);
		}
		if (eel->codehandleBlock)
		{
			if (eel->samplesBlock)
				*eel->samplesBlock = (float)n;
			NSEEL_code_execute(eel->codehandleBlock);
		}
		for (i = 0; i < n; i++)
		{
			*eel->input1 = jdsp->tmpBuffer[0][i];
			*eel->input2 = jdsp->tmpBuffer[1][i];
			NSEEL_code_execute(eel->codehandleProcess);
			// Prevent broken scripts (returning NaN or inf) causing permanent audio loss
			if (isinf((float)*eel->input1) || isnan((float)*eel->input1))
				jdsp->tmpBuffer[0][i] = 0;
			else
				jdsp->tmpBuffer[0][i] = (float)*eel->input1;
			if (isinf((float)*eel->input2) || isnan((float)*eel->input2))
				jdsp->tmpBuffer[1][i] = 0;
			else
				jdsp->tmpBuffer[1][i] = (float)*eel->input2;
		}
	}
	__atomic_sub_fetch(&jdsp->eelInProcess, 1, __ATOMIC_ACQ_REL);
}
