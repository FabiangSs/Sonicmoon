void NSEEL_HOSTSTUB_EnterMutex() { }
void NSEEL_HOSTSTUB_LeaveMutex() { }
#include <time.h>
#include "../jdsp_header.h"
void LiveProgConstructor(JamesDSPLib *jdsp)
{
	LiveProg *pg = &jdsp->eel;
    pg->active = 1;
	pg->compileSucessfully = 0;
	pg->codehandleInit = 0;
	pg->codehandleProcess = 0;
	pg->vm = NSEEL_VM_alloc(); // create virtual machine
	pg->vmFs = NSEEL_VM_regvar(pg->vm, "srate");
	*pg->vmFs = jdsp->fs;
	pg->input1 = NSEEL_VM_regvar(pg->vm, "spl0");
	pg->input2 = NSEEL_VM_regvar(pg->vm, "spl1");
}
void LiveProgDestructor(JamesDSPLib *jdsp)
{
	if (jdsp->eel.vm)
	{
		NSEEL_code_free(jdsp->eel.codehandleInit);
		NSEEL_code_free(jdsp->eel.codehandleProcess);
		NSEEL_VM_free(jdsp->eel.vm);
	}
}
void LiveProgEnable(JamesDSPLib *jdsp)
{
	*jdsp->eel.vmFs = jdsp->fs;
	jdsp->liveprogEnabled = 1;
}
void LiveProgDisable(JamesDSPLib *jdsp)
{
	jdsp->liveprogEnabled = 0;
}
int LiveProgLoadCode(JamesDSPLib *jdsp, char *codeTextInit, char *codeTextProcess)
{
	LiveProg *pg = &jdsp->eel;
	pg->compileSucessfully = 0;
	compileContext *ctx = (compileContext*)pg->vm;
	NSEEL_VM_freevars(pg->vm);
	NSEEL_init_memRegion(pg->vm);
	memset(ctx->ram_state, 0, sizeof(ctx->ram_state));
	pg->vmFs = NSEEL_VM_regvar(pg->vm, "srate");
	*pg->vmFs = jdsp->fs;
	pg->input1 = NSEEL_VM_regvar(pg->vm, "spl0");
	pg->input2 = NSEEL_VM_regvar(pg->vm, "spl1");
	if (pg->codehandleInit)
	{
		NSEEL_code_free(pg->codehandleInit);
		pg->codehandleInit = 0;
	}
	if (pg->codehandleProcess)
	{
		NSEEL_code_free(pg->codehandleProcess);
		pg->codehandleProcess = 0;
	}
	ctx->functions_common = 0;
	pg->codehandleInit = NSEEL_code_compile_ex(pg->vm, codeTextInit, 0, 1);
	if (!pg->codehandleInit)
	{
		pg->compileSucessfully = 0;
		return -1;
	}
	NSEEL_code_execute(pg->codehandleInit);
	pg->codehandleProcess = NSEEL_code_compile(pg->vm, codeTextProcess, 0);
	if (pg->codehandleInit && pg->codehandleProcess)
	{
		if (pg->codehandleProcess)
			pg->compileSucessfully = 1;
		else
			pg->compileSucessfully = 0;
	}
	else
	{
		pg->compileSucessfully = 0;
		return -3;
	}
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
	default:
		return "No syntax errors detected";
	}
}
int LiveProgStringParser(JamesDSPLib *jdsp, char *eelCode)
{
	long long strLen;
	const char *initSegment;
	const char *processSegment;
	char *codeTextInit = 0;
	char *codeTextProcess = 0;
	int errorMsg = 1;
	int result;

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

	strLen = (long long)strlen(eelCode);
	initSegment = strstr(eelCode, "@init");
	if (!initSegment)
	{
		result = 0;
		goto done;
	}
	initSegment += 6;
	processSegment = strstr(eelCode, "@sample");
	if (!processSegment)
	{
		result = -2;
		goto done;
	}
	processSegment += 8;

	codeTextInit = (char*)malloc(strLen * sizeof(char));
	codeTextProcess = (char*)malloc(strLen * sizeof(char));
	if (!codeTextInit || !codeTextProcess)
	{
		result = -1;
		goto done;
	}
	memset(codeTextInit, 0, strLen * sizeof(char));
	memset(codeTextProcess, 0, strLen * sizeof(char));
	if (initSegment < processSegment)
	{
		long long cpyLen = processSegment - initSegment - (8 + 1);
		if (cpyLen > 0)
			strncpy(codeTextInit, initSegment, cpyLen);
		if (processSegment - eelCode < strLen)
			strcpy(codeTextProcess, processSegment);
		errorMsg = LiveProgLoadCode(jdsp, codeTextInit, codeTextProcess);
	}
	else
	{
		strcpy(codeTextInit, initSegment);
		long long cpyLen = initSegment - processSegment - (6 + 1);
		if (cpyLen > 0)
			strncpy(codeTextProcess, processSegment, cpyLen);
		errorMsg = LiveProgLoadCode(jdsp, codeTextInit, codeTextProcess);
	}
	result = errorMsg;

done:
	free(codeTextInit);
	free(codeTextProcess);
	__atomic_store_n(&jdsp->eelUpdating, 0, __ATOMIC_RELEASE);
	jdsp_unlock(jdsp);
	return result;
}
void LiveProgProcess(JamesDSPLib *jdsp, size_t n)
{
	LiveProg *eel = &jdsp->eel;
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
		for (size_t i = 0; i < n; i++)
		{
			*eel->input1 = jdsp->tmpBuffer[0][i];
			*eel->input2 = jdsp->tmpBuffer[1][i];
				NSEEL_code_execute(eel->codehandleProcess);
			    // Prevent broken scripts (returning NaN or inf) causing permanent audio loss
			    if(isinf((float)*eel->input1) || isnan((float)*eel->input1))
				jdsp->tmpBuffer[0][i] = 0;
			    else
				jdsp->tmpBuffer[0][i] = (float)*eel->input1;
		
			    if(isinf((float)*eel->input2) || isnan((float)*eel->input2))
				jdsp->tmpBuffer[1][i] = 0;
			    else
				jdsp->tmpBuffer[1][i] = (float)*eel->input2;
		}
	}
	__atomic_sub_fetch(&jdsp->eelInProcess, 1, __ATOMIC_ACQ_REL);
}
