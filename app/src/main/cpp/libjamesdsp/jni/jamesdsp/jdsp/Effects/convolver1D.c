#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <math.h>
#include <float.h>
#include <time.h>
#include "../jdsp_header.h"

void Convolver1DEnable(JamesDSPLib *jdsp)
{
	if (__atomic_load_n(&jdsp->convRuntime, __ATOMIC_ACQUIRE))
		jdsp->convolverEnabled = 1;
}
void Convolver1DDisable(JamesDSPLib *jdsp)
{
	jdsp->convolverEnabled = 0;
}
void Convolver1DConstructor(JamesDSPLib *jdsp)
{
	memset(&jdsp->conv, 0, sizeof(jdsp->conv));
	__atomic_store_n(&jdsp->convRuntime, (JDSPConvRuntime *)0, __ATOMIC_RELEASE);
	__atomic_store_n(&jdsp->convReaders, 0u, __ATOMIC_RELEASE);
}

/* Audio thread readers. */
static void Convolver1DRuntimeFree(JDSPConvRuntime *rt)
{
	if (!rt)
		return;
	if (rt->conv1d2x2_S_S)
	{
		FFTConvolver2x2Free(rt->conv1d2x2_S_S);
		free(rt->conv1d2x2_S_S);
	}
	if (rt->conv1d2x2_T_S)
	{
		TwoStageFFTConvolver2x2Free(rt->conv1d2x2_T_S);
		free(rt->conv1d2x2_T_S);
	}
	if (rt->conv1d2x4x2_S_S)
	{
		FFTConvolver2x4x2Free(rt->conv1d2x4x2_S_S);
		free(rt->conv1d2x4x2_S_S);
	}
	if (rt->conv1d2x4x2_T_S)
	{
		TwoStageFFTConvolver2x4x2Free(rt->conv1d2x4x2_T_S);
		free(rt->conv1d2x4x2_T_S);
	}
	free(rt);
}

/* Wait until the audio thread has left the previous runtime, then free it.
 * This runs on the configuration thread only. */
static void Convolver1DWaitAndFree(JamesDSPLib *jdsp, JDSPConvRuntime *old)
{
	if (!old)
		return;
	while (__atomic_load_n(&jdsp->convReaders, __ATOMIC_ACQUIRE) != 0)
	{
		struct timespec req;
		req.tv_sec = 0;
		req.tv_nsec = 500000; /* 0.5 ms */
		nanosleep(&req, NULL);
	}
	Convolver1DRuntimeFree(old);
}

void Convolver1DSwapRuntime(JamesDSPLib *jdsp, JDSPConvRuntime *newRuntime)
{
	JDSPConvRuntime *old = __atomic_exchange_n(&jdsp->convRuntime, newRuntime, __ATOMIC_ACQ_REL);
	Convolver1DWaitAndFree(jdsp, old);
}

void Convolver1DDestructor(JamesDSPLib *jdsp)
{
	JDSPConvRuntime *old = __atomic_exchange_n(&jdsp->convRuntime, (JDSPConvRuntime *)0, __ATOMIC_ACQ_REL);
	Convolver1DWaitAndFree(jdsp, old);
}

static void Convolver1DProcessFFTConvolver2x2(JamesDSPLib *jdsp, JDSPConvRuntime *rt, size_t n)
{
	FFTConvolver2x2Process(rt->conv1d2x2_S_S, jdsp->tmpBuffer[0], jdsp->tmpBuffer[1], jdsp->tmpBuffer[0], jdsp->tmpBuffer[1], (unsigned int)n);
}
static void Convolver1DProcessTwoStageFFTConvolver2x2(JamesDSPLib *jdsp, JDSPConvRuntime *rt, size_t n)
{
	TwoStageFFTConvolver2x2Process(rt->conv1d2x2_T_S, jdsp->tmpBuffer[0], jdsp->tmpBuffer[1], jdsp->tmpBuffer[0], jdsp->tmpBuffer[1], (unsigned int)n);
}
static void Convolver1DProcessFFTConvolver2x4x2(JamesDSPLib *jdsp, JDSPConvRuntime *rt, size_t n)
{
	FFTConvolver2x4x2Process(rt->conv1d2x4x2_S_S, jdsp->tmpBuffer[0], jdsp->tmpBuffer[1], jdsp->tmpBuffer[0], jdsp->tmpBuffer[1], (unsigned int)n);
}
static void Convolver1DProcessTwoStageFFTConvolver2x4x2(JamesDSPLib *jdsp, JDSPConvRuntime *rt, size_t n)
{
	TwoStageFFTConvolver2x4x2Process(rt->conv1d2x4x2_T_S, jdsp->tmpBuffer[0], jdsp->tmpBuffer[1], jdsp->tmpBuffer[0], jdsp->tmpBuffer[1], (unsigned int)n);
}

int Convolver1DLoadImpulseResponse(JamesDSPLib *jdsp, float *tempImpulseFloat, unsigned int impChannels, size_t impulseLengthActual, char updateOld)
{
	/* Configuration thread only. The audio thread never enters this function,
	 * so all allocations happen off the audio path. */
	jdsp_lock(jdsp);

	if (updateOld)
	{
		float *copy = (float *)malloc(impChannels * impulseLengthActual * sizeof(float));
		if (!copy)
		{
			jdsp_unlock(jdsp);
			return -2;
		}
		memcpy(copy, tempImpulseFloat, impChannels * impulseLengthActual * sizeof(float));
		if (jdsp->impulseResponseStorage.impulseResponse)
			free(jdsp->impulseResponseStorage.impulseResponse);
		jdsp->impulseResponseStorage.impulseResponse = copy;
		jdsp->impulseResponseStorage.impChannels = impChannels;
		jdsp->impulseResponseStorage.impulseLengthActual = impulseLengthActual;
	}

	float **finalImpulse = (float **)malloc(impChannels * sizeof(float *));
	JDSPConvRuntime *rt = (JDSPConvRuntime *)calloc(1, sizeof(JDSPConvRuntime));
	int ret = 1;

	if (!finalImpulse || !rt)
	{
		ret = 0;
		goto done;
	}
	memset(finalImpulse, 0, impChannels * sizeof(float *));

	for (unsigned int i = 0; i < impChannels; i++)
	{
		float *channelbuf = (float *)malloc(impulseLengthActual * sizeof(float));
		if (!channelbuf)
		{
			ret = 0;
			goto done;
		}
		float *p = tempImpulseFloat + i;
		for (unsigned int j = 0; j < impulseLengthActual; j++)
			channelbuf[j] = p[j * impChannels];
		finalImpulse[i] = channelbuf;
	}

	unsigned int seg2Len = 0;
	if (selectConvPartitions(jdsp, impulseLengthActual, &seg2Len) == 1)
	{
		if (impChannels == 1)
		{
			rt->conv1d2x2_S_S = (FFTConvolver2x2 *)malloc(sizeof(FFTConvolver2x2));
			if (!rt->conv1d2x2_S_S)
			{
				ret = 0;
				goto done;
			}
			FFTConvolver2x2Init(rt->conv1d2x2_S_S);
			ret = FFTConvolver2x2LoadImpulseResponse(rt->conv1d2x2_S_S, (unsigned int)jdsp->blockSize, finalImpulse[0], finalImpulse[0], impulseLengthActual);
			if (!ret)
			{
				free(rt->conv1d2x2_S_S);
				rt->conv1d2x2_S_S = 0;
				goto done;
			}
			rt->process = Convolver1DProcessFFTConvolver2x2;
		}
		if (impChannels == 2)
		{
			rt->conv1d2x2_S_S = (FFTConvolver2x2 *)malloc(sizeof(FFTConvolver2x2));
			if (!rt->conv1d2x2_S_S)
			{
				ret = 0;
				goto done;
			}
			FFTConvolver2x2Init(rt->conv1d2x2_S_S);
			ret = FFTConvolver2x2LoadImpulseResponse(rt->conv1d2x2_S_S, (unsigned int)jdsp->blockSize, finalImpulse[0], finalImpulse[1], impulseLengthActual);
			if (!ret)
			{
				free(rt->conv1d2x2_S_S);
				rt->conv1d2x2_S_S = 0;
				goto done;
			}
			rt->process = Convolver1DProcessFFTConvolver2x2;
		}
		if (impChannels == 4)
		{
			rt->conv1d2x4x2_S_S = (FFTConvolver2x4x2 *)malloc(sizeof(FFTConvolver2x4x2));
			if (!rt->conv1d2x4x2_S_S)
			{
				ret = 0;
				goto done;
			}
			FFTConvolver2x4x2Init(rt->conv1d2x4x2_S_S);
			ret = FFTConvolver2x4x2LoadImpulseResponse(rt->conv1d2x4x2_S_S, (unsigned int)jdsp->blockSize, finalImpulse[0], finalImpulse[1], finalImpulse[2], finalImpulse[3], impulseLengthActual);
			if (!ret)
			{
				free(rt->conv1d2x4x2_S_S);
				rt->conv1d2x4x2_S_S = 0;
				goto done;
			}
			rt->process = Convolver1DProcessFFTConvolver2x4x2;
		}
	}
	else
	{
		if (seg2Len < 1)
			seg2Len = 1;
		if (impChannels == 1)
		{
			rt->conv1d2x2_T_S = (TwoStageFFTConvolver2x2 *)malloc(sizeof(TwoStageFFTConvolver2x2));
			if (!rt->conv1d2x2_T_S)
			{
				ret = 0;
				goto done;
			}
			TwoStageFFTConvolver2x2Init(rt->conv1d2x2_T_S);
			ret = TwoStageFFTConvolver2x2LoadImpulseResponse(rt->conv1d2x2_T_S, (unsigned int)jdsp->blockSize, seg2Len, finalImpulse[0], finalImpulse[0], impulseLengthActual);
			if (!ret)
			{
				free(rt->conv1d2x2_T_S);
				rt->conv1d2x2_T_S = 0;
				goto done;
			}
			rt->process = Convolver1DProcessTwoStageFFTConvolver2x2;
		}
		if (impChannels == 2)
		{
			rt->conv1d2x2_T_S = (TwoStageFFTConvolver2x2 *)malloc(sizeof(TwoStageFFTConvolver2x2));
			if (!rt->conv1d2x2_T_S)
			{
				ret = 0;
				goto done;
			}
			TwoStageFFTConvolver2x2Init(rt->conv1d2x2_T_S);
			ret = TwoStageFFTConvolver2x2LoadImpulseResponse(rt->conv1d2x2_T_S, (unsigned int)jdsp->blockSize, seg2Len, finalImpulse[0], finalImpulse[1], impulseLengthActual);
			if (!ret)
			{
				free(rt->conv1d2x2_T_S);
				rt->conv1d2x2_T_S = 0;
				goto done;
			}
			rt->process = Convolver1DProcessTwoStageFFTConvolver2x2;
		}
		if (impChannels == 4)
		{
			rt->conv1d2x4x2_T_S = (TwoStageFFTConvolver2x4x2 *)malloc(sizeof(TwoStageFFTConvolver2x4x2));
			if (!rt->conv1d2x4x2_T_S)
			{
				ret = 0;
				goto done;
			}
			TwoStageFFTConvolver2x4x2Init(rt->conv1d2x4x2_T_S);
			ret = TwoStageFFTConvolver2x4x2LoadImpulseResponse(rt->conv1d2x4x2_T_S, (unsigned int)jdsp->blockSize, seg2Len, finalImpulse[0], finalImpulse[1], finalImpulse[2], finalImpulse[3], impulseLengthActual);
			if (!ret)
			{
				free(rt->conv1d2x4x2_T_S);
				rt->conv1d2x4x2_T_S = 0;
				goto done;
			}
			rt->process = Convolver1DProcessTwoStageFFTConvolver2x4x2;
		}
	}

done:
	if (finalImpulse)
	{
		for (unsigned int i = 0; i < impChannels; i++)
			if (finalImpulse[i])
				free(finalImpulse[i]);
		free(finalImpulse);
	}
	if (!ret)
	{
		/* Build failed. Keep the previous runtime active and free the partial one. */
		Convolver1DRuntimeFree(rt);
	}
	else
	{
		rt->blockSize = jdsp->blockSize;
		/* Publish the fully built runtime, then retire the previous one. */
		Convolver1DSwapRuntime(jdsp, rt);
	}
	jdsp_unlock(jdsp);
	if (!ret)
		return -2;
	return 1;
}
