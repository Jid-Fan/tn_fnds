// UTAU�p���������G���W���wtn_fnds�x version 0.0.6    2012/3/31
//
// ���̃v���O�����͐X�����뎁��WORLD��UTAU�����G���W���w�G�^�[�i���t�H�[�X�u���T���v���[ 
// �W�F���g���[�E�E�B�[�v�X�@�`����͎��ʁC�������ʁ`�x(EFB-GW)���J�X�^�}�C�Y���A�A������
// �q�����x�A�ꕔ�̃t���O�ɑΉ����������̂ł��B
// �쐬�ɓ�����A�����^�Ҋ�����world4utau�̃\�[�X�����p�����Ă��������܂����B
//
// ---�ȉ����{�̃R�����g
//
// �G�^�[�i���t�H�[�X�u���T���v���[ �W�F���g���[�E�E�B�[�v�X�@�`����͎��ʁC�������ʁ`
// �l�^�ł͂��߂�WORLD��UTAU�����G���W���ł��DWORLD 0.0.4���K���K���ς��Ă���̂ŁC
// ���̃v���O������WORLD�Ƃ͕ʕ����Ǝv�����ق����ǂ��ł��D
// �v���`�i�̐����͐番���ł̏��x��\���Ă��āC850�ȏオ�v���`�i�ƔF�߂���D
// �����Pt100�Ƃ����̂́C�v���`�i�Ƃ͂����Ȃ��ʂ̉����i�{�v���O�����ɂ�����V�@�\�j�ł��D

#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <assert.h>

#include <windows.h>

#include "world.h"
#include "tn_fnds_ext.h"
#include "wavread.h"

#include <math.h>

inline DWORD timeGetTime() { return (DWORD)time(NULL) * 1000; }

/*
 * Long notes repeat the loop region over and over.  When that region
 * still carries the attack glide, every wrap drops the pitch back to the
 * bottom of the glide and the note grows a repeating "b" - a step of a
 * couple of hundred cents.  Frame level mixing cannot hide that, because
 * the step is in the pitch, not in the waveform.
 *
 * Set TN_STABLE_LOOP=0 at build time to restore the old loop bounds.
 */
#ifndef TN_STABLE_LOOP
#define TN_STABLE_LOOP 1
#endif

/*
 * Two independent heuristics can move the loop bounds for long notes.
 * They are kept as separate switches so the two can be bisected
 * independently when a loop seam misbehaves on a particular voicebank.
 */
#ifndef TN_STABLE_LOOP_STEADY
#define TN_STABLE_LOOP_STEADY 1
#endif
#ifndef TN_STABLE_LOOP_MATCH
#define TN_STABLE_LOOP_MATCH 1
#endif

#if TN_STABLE_LOOP
/*
 * Fallback for material without a usable pitch (screams, growls, fry):
 * pick the sub-range of the loop region whose end best matches its own
 * start in waveform and level, so the wrap is as close to seamless as
 * the sample allows.  Longer ranges are preferred, all else equal.
 */
static int findMatchedLoopRegion(const double *x, int signalLen, int fs,
                                 int startMs, int endMs, int *outStartMs,
                                 int *outEndMs)
{
    if(x == NULL || signalLen <= 0 || fs <= 0) return 0;
    int totalMs = (int)((double)signalLen * 1000.0 / (double)fs);
    if(endMs > totalMs) endMs = totalMs;
    int span = endMs - startMs;
    if(span < 160) return 0;

    int dec = 4, fs2 = fs / dec, n2 = signalLen / dec;
    if(fs2 < 1000 || n2 < 1000) return 0;
    double *y = (double *)malloc(sizeof(double) * (size_t)n2);
    if(y == NULL) return 0;
    for(int i = 0; i < n2; i++) y[i] = x[i * dec];

    int win = 15 * fs2 / 1000;
    int minLen = span * 6 / 10;
    if(minLen < 120) minLen = 120;
    double best = 1.0e30;
    double bestCorr = 0.0;
    int bestS = -1, bestE = -1;
    for(int len = minLen; len <= span - win / 4; len += 10)
    {
        for(int s = startMs; s + len <= endMs - win / 4; s += 5)
        {
            int e = s + len;
            int a = s * fs2 / 1000 - win, b = e * fs2 / 1000 - win;
            if(a < 0 || b < 0 || a + 2 * win > n2 || b + 2 * win > n2) continue;
            double ma = 0, mb = 0;
            for(int k = 0; k < 2 * win; k++) { ma += y[a + k]; mb += y[b + k]; }
            ma /= 2 * win; mb /= 2 * win;
            double va = 0, vb = 0, cab = 0;
            for(int k = 0; k < 2 * win; k++)
            {
                double da = y[a + k] - ma, db = y[b + k] - mb;
                va += da * da; vb += db * db; cab += da * db;
            }
            if(va < 1.0e-12 || vb < 1.0e-12) continue;
            double corr = cab / sqrt(va * vb);
            double score = (1.0 - corr)
                + 0.5 * fabs(log(sqrt(vb / va))) - 0.3 * ((double)len / span);
            if(score < best) { best = score; bestS = s; bestE = e; bestCorr = corr; }
        }
    }
    double origCorr = -2.0;
    {
        int a = startMs * fs2 / 1000 - win, b = endMs * fs2 / 1000 - win;
        if(a >= 0 && b >= 0 && a + 2 * win <= n2 && b + 2 * win <= n2)
        {
            double ma = 0, mb = 0;
            for(int k = 0; k < 2 * win; k++) { ma += y[a + k]; mb += y[b + k]; }
            ma /= 2 * win; mb /= 2 * win;
            double va = 0, vb = 0, cab = 0;
            for(int k = 0; k < 2 * win; k++)
            {
                double da = y[a + k] - ma, db = y[b + k] - mb;
                va += da * da; vb += db * db; cab += da * db;
            }
            if(va >= 1.0e-12 && vb >= 1.0e-12)
                origCorr = cab / sqrt(va * vb);
        }
    }
    free(y);
    if(bestS < 0) return 0;

    /*
     * Moving the bounds is only worth it when the wrap really becomes
     * better.  A small improvement means the search merely wandered to a
     * different point of an equally rough region, and the moved loop can
     * beat against the grain clock and produce bursts that were not there
     * before.  Keep the original bounds in that case.
     */
    if(origCorr < -1.0) return 0;
    if(bestCorr < 0.5 || bestCorr < origCorr + 0.15) return 0;
    if(bestS - startMs < 40 && endMs - bestE < 40) return 0;

    *outStartMs = bestS;
    *outEndMs = bestE;
    return 1;
}

/*
 * Find the longest stretch inside the loop region whose pitch stays
 * steady.  Everything is measured on the source waveform itself, so the
 * result does not depend on a .frq sidecar and stays correct when the
 * resampler is built to ignore .frq files.
 *
 * Returns 1 and writes the region start (in milliseconds, on the same
 * timeline as startMs) when a long enough steady stretch exists.
 */
static int findSteadyLoopStart(const double *x, int signalLen, int fs,
                               int startMs, int endMs, int *outStartMs)
{
    if(x == NULL || signalLen <= 0 || fs <= 0) return 0;
    if(startMs < 0) startMs = 0;
    int totalMs = (int)((double)signalLen * 1000.0 / (double)fs);
    if(endMs > totalMs) endMs = totalMs;
    if(endMs - startMs < 240) return 0;

    /* Voice loops live far below 1 kHz, so a half rate copy gives the
     * same answer with a quarter of the work. */
    int dec = 2;
    int fs2 = fs / dec;
    int n2 = signalLen / dec;
    if(fs2 < 200 || n2 < 256) return 0;
    double *y = (double *)malloc(sizeof(double) * (size_t)n2);
    if(y == NULL) return 0;
    for(int i = 0; i < n2; i++) y[i] = x[i * dec];

    int hopMs = 10;
    int winMs = 40;
    int win = winMs * fs2 / 1000;
    int minLag = fs2 / 1000;
    int maxLag = fs2 / 70;
    if(minLag < 2) minLag = 2;
    if(maxLag > win / 2 - 1) maxLag = win / 2 - 1;
    if(maxLag <= minLag) { free(y); return 0; }

    int frames = (endMs - startMs) / hopMs;
    if(frames < 16) { free(y); return 0; }

    double *f0v = (double *)malloc(sizeof(double) * (size_t)frames);
    double *perv = (double *)malloc(sizeof(double) * (size_t)frames);
    double *lvlv = (double *)malloc(sizeof(double) * (size_t)frames);
    double *scratch = (double *)malloc(sizeof(double) * (size_t)frames);
    if(f0v == NULL || perv == NULL || lvlv == NULL || scratch == NULL)
    {
        free(y); free(f0v); free(perv); free(lvlv); free(scratch);
        return 0;
    }

    for(int i = 0; i < frames; i++)
    {
        int center = (startMs + i * hopMs + hopMs / 2) * fs2 / 1000;
        int a = center - win / 2;
        if(a < 0) a = 0;
        int b = a + win;
        if(b > n2) b = n2;
        int len = b - a;
        if(len < win / 2)
        {
            f0v[i] = 0.0; perv[i] = 0.0; lvlv[i] = 0.0;
            continue;
        }
        double mean = 0.0;
        for(int k = a; k < b; k++) mean += y[k];
        mean /= (double)len;
        double energy = 0.0;
        for(int k = a; k < b; k++)
        {
            double d = y[k] - mean;
            energy += d * d;
        }
        lvlv[i] = sqrt(energy / (double)len);
        if(energy < 1.0e-12)
        {
            f0v[i] = 0.0; perv[i] = 0.0;
            continue;
        }
        double best = -1.0;
        int bestLag = 0;
        for(int lag = minLag; lag <= maxLag; lag++)
        {
            double acc = 0.0;
            for(int k = a; k + lag < b; k++)
                acc += (y[k] - mean) * (y[k + lag] - mean);
            if(acc > best) { best = acc; bestLag = lag; }
        }
        perv[i] = best / energy;
        f0v[i] = bestLag > 0 ? (double)fs2 / (double)bestLag : 0.0;
    }

    /* Median pitch and median level over the voiced frames. */
    int voiced = 0;
    for(int i = 0; i < frames; i++)
        if(perv[i] > 0.45 && f0v[i] >= 70.0 && f0v[i] <= 1200.0)
            scratch[voiced++] = f0v[i];
    if(voiced < 8)
    {
        free(y); free(f0v); free(perv); free(lvlv); free(scratch);
        return 0;
    }
    for(int i = 1; i < voiced; i++)
    {
        double key = scratch[i];
        int j = i - 1;
        while(j >= 0 && scratch[j] > key) { scratch[j + 1] = scratch[j]; j--; }
        scratch[j + 1] = key;
    }
    double medF0 = scratch[voiced / 2];

    voiced = 0;
    for(int i = 0; i < frames; i++)
        if(perv[i] > 0.45 && f0v[i] >= 70.0 && f0v[i] <= 1200.0)
            scratch[voiced++] = lvlv[i];
    for(int i = 1; i < voiced; i++)
    {
        double key = scratch[i];
        int j = i - 1;
        while(j >= 0 && scratch[j] > key) { scratch[j + 1] = scratch[j]; j--; }
        scratch[j + 1] = key;
    }
    double medLevel = scratch[voiced / 2];

    /* Longest run of frames that stay within a third of a semitone of the
     * median pitch and are not far below the median level.  Two bad
     * frames in a row are tolerated so a small wobble does not cut the
     * run in half. */
    int bestStart = -1;
    int bestLen = 0;
    int runStart = -1;
    int runLen = 0;
    int miss = 0;
    for(int i = 0; i < frames; i++)
    {
        int ok = 0;
        if(perv[i] > 0.45 && f0v[i] >= 70.0 && f0v[i] <= 1200.0 &&
           lvlv[i] > medLevel * 0.4)
        {
            double cents = 1200.0 * log(f0v[i] / medF0) / log(2.0);
            if(fabs(cents) <= 35.0) ok = 1;
        }
        if(ok)
        {
            if(runStart < 0) { runStart = i; runLen = 1; }
            else runLen++;
            miss = 0;
            if(runLen > bestLen) { bestLen = runLen; bestStart = runStart; }
        }
        else if(runStart >= 0)
        {
            miss++;
            if(miss > 2) { runStart = -1; runLen = 0; miss = 0; }
        }
    }

    free(y); free(f0v); free(perv); free(lvlv); free(scratch);

    /* A steady stretch shorter than this cannot carry a loop. */
    if(bestStart < 0 || bestLen * hopMs < 120) return 0;
    *outStartMs = startMs + bestStart * hopMs;
    return 1;
}
#endif

// 13�����̂���
// 1 ���̓t�@�C���iOK�j
// 2 �o�̓t�@�C���iOK�j
// 3 ���K�iOK�j
// 4 �q�����x
// 5 �t���O�i�����j(OK)
// 6 �I�t�Z�b�g
// 7 ��������
// 8 �q����
// 9 �u�����N
// 10 �{�����[�� (OK)
// 11 ���W�����[�V���� (OK)
// 12 �e���|
// 13 �s�b�`�x���h

// ���̓V�t�g�� [msec]
#define FRAMEPERIOD 2.0

#pragma comment(lib, "winmm.lib")



void F0ToFile(double* f0, int tLen)
{
	FILE *file;
	int i;

	file = fopen("/tmp/f0list.txt", "w");
	for(i = 0; i < tLen; i++)
	{
		fprintf(file,"%d,%f\n",i ,f0[i]);
	}
	fclose(file);
}

void speqToFile(fft_complex * spec, int fftl)
{
	FILE *file;
	int i;

	file = fopen("/tmp/speqlist.txt", "w");
	for(i = 0; i < fftl/2+1; i++)
	{
		fprintf(file,"%d,%f\n",i ,spec[i][0]);
	}
	fclose(file);
}


void createFinalPitch(double *f0, int tLen, double *pitchBend, int bLen, int signalLen, int offset, int fs, double tempo)
{
	int i;
	double *time1, *time2, *pitch;
	int pStep;
	pStep = (int)(60.0 / 96.0 / tempo * fs + 0.5);
	time1 = (double *)malloc(sizeof(double) * tLen);
	time2 = (double *)malloc(sizeof(double) * bLen);
	pitch = (double *)malloc(sizeof(double) * tLen);



	for(i = 0;i < tLen;i++) time1[i] = (double)i * FRAMEPERIOD;
    for(i = 0;i < bLen;i++) time2[i] = (double)i * pStep / (double)fs * 1000.0 + offset/1000.0;
	time2[0] = 0;
	interp1(time2, pitchBend, bLen, time1, tLen, pitch);

	for(i = (int)(offset*FRAMEPERIOD/1000);i < tLen;i++) f0[i] *= pitch[i];

//	for(i = 0;i < tLen;i+=10)
//	{
//		printf("%f\n", pitch[i]);
//	}

	free(time1); free(time2); free(pitch);
}

int base64decoderForUtau(char x, char y)
{
	int ans1, ans2, ans;

	if(x=='+') ans1 = 62;
	if(x=='/') ans1 = 63;
	if(x>='0' && x <= '9') ans1 = x+4;
	if(x>='A' && x <= 'Z') ans1 = x-65;
	if(x>='a' && x <= 'z') ans1 = x-71;

	if(y=='+') ans2 = 62;
	if(y=='/') ans2 = 63;
	if(y>='0' && y <= '9') ans2 = y+4;
	if(y>='A' && y <= 'Z') ans2 = y-65;
	if(y>='a' && y <= 'z') ans2 = y-71;

	ans = (ans1<<6) | ans2;
	if(ans >= 2048) ans -= 4096;
	return ans;
}

int getF0Contour(char *input, double *output)
{
	int i, j, count, length;
	i = 0;
	count = 0;
	double tmp;

	tmp = 0.0;
	while(input[i] != '\0')
	{
		if(input[i] == '#')
		{ // �ʍ�Ƃɂ����Ă�����Ⴂ
			length = 0;
			for(j = i+1;input[j]!='#';j++)
			{
				length = length*10 + input[j]-'0';
			}
			i = j+1;
			for(j = 0;j < length;j++)
			{
				output[count++] = tmp;
			}
		}
		else
		{
			tmp = pow(2.0, (double)base64decoderForUtau(input[i], input[i+1]) / 1200.0);
			output[count++] = tmp;
			i+=2;
		}
	}

	return count;
}

//�����^�Ҋ�����world4utau.cpp����ڐA
double getFreqAvg(double f0[], int tLen)
{
	int i, j;
	double value = 0, r;
	double p[6], q;
	double freq_avg = 0;
	double base_value = 0;
	for (i = 0; i < tLen; i++)
	{
		value = f0[i];
		if (value < 1000.0 && value > 55.0)
		{
			r = 1.0;
			//�A�����ċ߂��l�̏ꍇ�̃E�G�C�g���d������
			for (j = 0; j <= 5; j++)
			{
				if (i > j) {
					q = f0[i - j - 1] - value;
					p[j] = value / (value + q * q);
				} else {
					p[j] = 1/(1 + value);
				}
				r *= p[j];
			}
			freq_avg += value * r;
			base_value += r;
		}
	}
	if (base_value > 0) freq_avg /= base_value;
	return freq_avg;
}
//�����^�Ҋ�����world4utau.cpp����ڐA
int get64(int c)
{
    if (c >= '0' && c <='9')
    {
        return c - '0' + 52;
    }
    else if (c >= 'A' && c <='Z')
    {
        return c - 'A';
    }
    else if (c >= 'a' && c <='z')
    {
        return c - 'a' + 26;
    }
    else if (c == '+')
    {
        return 62;
    }
    else if (c == '/')
    {
        return 63;
    }
    else
    {
        return 0;
    }
}
//�����^�Ҋ�����world4utau.cpp����ڐA
int decpit(char *str, int *dst, int cnt)
{
	int len = 0;
	int i, n = 0;
	int k = 0, num, ii;
	if (str != NULL)
	{
		len = strlen(str);
		for (i = 0; i < len; i += 2)
		{
			if (str[i] == '#')
			{
				i++;
				sscanf(str + i, "%d", &num);
				for (ii = 0; ii < num && k < cnt; ii++) {
					dst[k++] = n;
				}
				while (str[i] != '#' && str[i] != 0) i++;
				i--;
			} 
			else
			{
				n = get64(str[i]) * 64 + get64(str[i + 1]);
				if (n > 2047) n -= 4096;
				if (k < cnt) {
					dst[k++] = n;
				}
			}
		}
	}
	return len;
}


void equalizingPicth(double *f0, int tLen, char *scaleParam, int modulationParam, int flag_t)
{
	int i;
	// �܂����ϒl�𒲂ׂ�D
	double averageF0;
	double modulation;

	modulation = (double)modulationParam / 100.0;

	averageF0 = getFreqAvg(f0, tLen);

	int scale;
	int octave;
	double targetF0;
	int bias = 0;

	// �ڕW�Ƃ��鉹�K�̓���
	if(scaleParam[1] == '#') bias = 1;

	switch(scaleParam[0])
	{
	case 'C':
		scale = -9+bias;
		break;
	case 'D':
		scale = -7+bias;
		break;
	case 'E':
		scale = -5;
		break;
	case 'F':
		scale = -4+bias;
		break;
	case 'G':
		scale = -2+bias;
		break;
	case 'A':
		scale = bias;
		break;
	case 'B':
		scale = 2;
		break;
	}
	octave = scaleParam[1+bias]-'0' - 4;
	targetF0 = 440 * pow(2.0,(double)octave) * pow(2.0, (double)scale/12.0);
	targetF0 *= pow(2, (double)flag_t/120);

	double tmp;
	
	if(averageF0 != 0.0)
	{
		for(i = 0;i < tLen;i++)
		{
			if(f0[i] != 0.0)
			{
				tmp = (f0[i]-averageF0)*modulation + averageF0;
				f0[i] = tmp * targetF0 / averageF0;
			}
		}
	}
	else
	{
		for(i = 0;i < tLen;i++)
		{
			if(f0[i] != 0.0)
			{
				f0[i] = targetF0;
			}
		}
	}
}

int stretchTime(double *f0, int tLen, int fftl, int *residualSpecgramIndex,
				 double *f02, int tLen2, int *residualSpecgramIndex2, int os, int st, int ed, int Length2, double vRatio, int mode)
{
	int i, k;
	int st2, ed2;

	st2 = min(tLen2, (int)((st-os) * vRatio + 0.5));  //�L�k��̎q�����t���[��
    ed2 = min(tLen2, (int)(Length2 + 0.5));     //������̃T���v����
	// �O��  
	for(i = 0;i < st2;i++)
	{
		k = max(0, min(tLen-1, int(i/vRatio) + os));
		f02[i] = f0[k];
		residualSpecgramIndex2[i] = residualSpecgramIndex[k];
	}
	// �㔼�i���[�v�������L�΂��j
	if(mode == 0)
	{
		i = st2;
		while(i < ed2)
		{
			for(k = st; k < ed - 2; k++)
			{
				if(i > ed2-1) break;
				f02[i] = f0[k];
				residualSpecgramIndex2[i] = residualSpecgramIndex[k];
				i++;
			}
			for(k = ed -1; k > st; k--)
				{
				if(i > ed2-1) break;
				f02[i] = f0[k];
				residualSpecgramIndex2[i] = residualSpecgramIndex[k];
				i++;
 			}
		}
	}
	else
	{
		// �㔼�iUTAU�������L�΂��j
		if(ed2-st2 > ed-st)//�����L�΂�
		{
			double ratio;
			ratio = (double)(ed-st)/(ed2-st2);
			for(i = st2;i < ed2; i++)
			{
				k = max(0, min(tLen-1, (int)((i - st2) * ratio + 0.5 + st)));
				f02[i] = f0[k];
				residualSpecgramIndex2[i] = residualSpecgramIndex[k];
			}
		}
		else
		{
			for(i = st2;i < ed2; i++)
			{
				k = st + (i - st2);
				f02[i] = f0[k];
				residualSpecgramIndex2[i] = residualSpecgramIndex[k];
			}
		}
	}

	return ed2;
}

void f0Lpf(double *f0, int tLen, int flag_d)
{
	int i;
	int addcount = 0;
	double addvalue = 0;
	double* newf0;
	newf0 = (double*)malloc(sizeof(double) * tLen);
		for(i = 0; i < min(tLen-1, flag_d); i++) 
	{
		if(f0[i] != 0.0)
		{
			addvalue += f0[i];
			addcount += 1;
		}
	}
	for(i = 0; i < tLen; i++)
	{	
			if(i - flag_d -1 >= 0)
		{
			if(f0[i - flag_d -1] != 0.0)
			{
				addvalue -= f0[i - flag_d -1];
				addcount -= 1;
			}
		}
		if(i + flag_d <= tLen - 1)
		{
			if(f0[i + flag_d] != 0.0)
			{
				addvalue += f0[i + flag_d];
				addcount += 1;
			}
		}
		if(f0[i] != 0)
		{
			newf0[i] = addvalue / addcount; 
		}
		else
		{
			newf0[i] = 0.0;
		}
	}
	for(i = 0; i < tLen; i++) f0[i] = newf0[i];
}

//�C�R���C�W���O�p�X�y�N�g���쐬
void createWaveSpec(double *x, int xLen, int fftl, int equLen, fft_complex **waveSpecgram)
{
	int i, j;

	double *waveBuff;
	fft_plan			wave_f_fft;				// fft�Z�b�g
	fft_complex		*waveSpec;	// �X�y�N�g��
	waveBuff = (double *)malloc(sizeof(double) * fftl);
	waveSpec = (fft_complex *)malloc(sizeof(fft_complex) * fftl);
	wave_f_fft = fft_plan_dft_r2c_1d(fftl, waveBuff, waveSpec, FFT_ESTIMATE);	

	int offset;

	for(i = 0;i < equLen;i++)
	{
		offset = i * fftl / 2;
		//�f�[�^���R�s�[
		for(j = 0;j < fftl; j++) waveBuff[j] = x[offset + j] * 
										(0.5 - 0.5 * cos(2.0*PI*(double)j/(double)fftl));//�����|����;

		//fft���s
		fft_execute(wave_f_fft);

		//�X�y�N�g�����i�[
		for(j = 0;j < fftl/2+1; j++)
		{
			waveSpecgram[i][j][0] = waveSpec[j][0];
			waveSpecgram[i][j][1] = waveSpec[j][1];
		}
	}

	fft_destroy_plan(wave_f_fft);
	free(waveBuff);
	free(waveSpec);

}

//�X�y�N�g������g�`���č\�z
void rebuildWave(double *x, int xLen, int fftl, int equLen, fft_complex **waveSpecgram)
{
	int i, j;
	double *waveBuff;
	fft_plan			wave_i_fft;				// fft�Z�b�g
	fft_complex		*waveSpec;	// �X�y�N�g��
	waveBuff = (double *)malloc(sizeof(double) * fftl);
	waveSpec = (fft_complex *)malloc(sizeof(fft_complex) * fftl);
	wave_i_fft = fft_plan_dft_c2r_1d(fftl, waveSpec, waveBuff, FFT_ESTIMATE);	

	int offset;
	for(i = 0;i < xLen;i++) x[i] = 0;

	for(i = 0;i < equLen;i++)
	{
		offset = i * fftl / 2;

		//�X�y�N�g�����i�[
		for(j = 0;j < fftl/2+1; j++)
		{
			waveSpec[j][0] = waveSpecgram[i][j][0];
			waveSpec[j][1] = waveSpecgram[i][j][1];
		}


		//fft���s
		fft_execute(wave_i_fft);

		for(j = 0;j < fftl; j++) waveBuff[j] /= fftl;

		//�f�[�^���R�s�[
		for(j = 0;j < fftl; j++) x[offset + j]  += waveBuff[j]; 

	}

	fft_destroy_plan(wave_i_fft);
	free(waveBuff);
	free(waveSpec);

}

//B�t���O�i���j��K�p����
void breath2(double *f0, int tLen, int fs, double *x, int xLen, fft_complex **waveSpecgram,int equLen, int fftl, int flag_B)
{
	int i, j;

	//�m�C�Yfft�̏���
	double *noiseData;
	double *noiseBuff;
	double *noise;
	fft_plan			noise_f_fft;				// fft�Z�b�g
	fft_plan			noise_i_fft;				// fft�Z�b�g
	fft_complex		*noiseSpec;	// �X�y�N�g��

	noiseData = (double *)malloc(sizeof(double) * xLen);
	for(i=0;i < xLen; i++) noiseData[i] = (double)rand()/RAND_MAX - 0.5;
	noise = (double *)malloc(sizeof(double) * xLen);
	for(i=0;i < xLen; i++) noise[i] = 0.0;
//	for(i=0;i < xLen; i++) noiseData[i] *= noiseData[i] * (noiseData[i] < 0)? -1 : 1;//�m�C�Y�̕��z��������
	noiseBuff = (double *)malloc(sizeof(double) * fftl);
	noiseSpec = (fft_complex *)malloc(sizeof(fft_complex) * fftl);
	noise_f_fft = fft_plan_dft_r2c_1d(fftl, noiseBuff, noiseSpec, FFT_ESTIMATE);	
	noise_i_fft = fft_plan_dft_c2r_1d(fftl, noiseSpec, noiseBuff, FFT_ESTIMATE);	

	//wavefft�̏���
	fft_complex		*waveSpec;	// �X�y�N�g��
	waveSpec = (fft_complex *)malloc(sizeof(fft_complex) * fftl);

	int offset;
	double volume;

	int SFreq, MFreq, EFreq;

	SFreq = (int)(fftl * 1500 / fs);//�u���X�J�n���g��
	MFreq = (int)(fftl * 5000 / fs);//�u���X�J�n���g��
	EFreq = (int)(fftl * 20000 / fs);//�u���X�̎��g����

	double nowIndex;
	int sIndex, eIndex;
	double nowF0;
	int specs, spece;
	double hs, he;
	int baion;

	for(i = 0; i < equLen; i++)
	{
		offset = i * fftl / 2;
		//�f�[�^���R�s�[
		for(j = 0;j < fftl; j++) noiseBuff[j] = noiseData[offset + j] *
										(0.5 - 0.5*cos(2.0*PI*(double)j/(double)fftl));//�����|����;

		//fft���s
		fft_execute(noise_f_fft);

		//�X�y�N�g����i���蔲���j
		for(j = 0;j < fftl/2+1; j++) waveSpec[j][0] = sqrt(waveSpecgram[i][j][0] * waveSpecgram[i][j][0] + waveSpecgram[i][j][1] * waveSpecgram[i][j][1]);
		for(j = 0;j < fftl/2+1; j++) waveSpec[j][0] = log10(waveSpec[j][0]+0.00000001);//�ΐ���
		for(j = 0;j < fftl/2+1; j++) waveSpec[j][1] = waveSpec[j][0];

		nowIndex = max(0.0, min((double)tLen-1, (double)(offset + fftl / 2) / fs * 1000 / FRAMEPERIOD));
		sIndex = min(tLen -2, (int)nowIndex);
		eIndex = sIndex + 1;
		
		nowF0 = (f0[sIndex] == 0 && f0[eIndex] == 0) ?  DEFAULT_F0 :
				(f0[sIndex] == 0) ? f0[eIndex] :
				(f0[eIndex] == 0) ? f0[sIndex] : 
									(f0[eIndex] - f0[sIndex]) * (nowIndex - sIndex) + f0[sIndex];

		specs = 0;
		hs = 0.0;
		j = 0;
		baion = 1;
		spece = 0;
		for(baion = 1;spece != fftl/2+1;baion++)
		{
			spece = min(fftl/2+1, (int)((double)fftl / fs * nowF0 * baion + 0.5));
			he = waveSpec[spece][1];
			for(j = specs;j < spece;j++)
			{
				waveSpec[j][0] = (he-hs)/(spece-specs)*(j-specs)+hs;
			}
			specs = spece;
			hs = he;
		}

		for(j = 0;j < fftl/2+1; j++) waveSpec[j][0] = pow(10, waveSpec[j][0]);//�U����

		//�m�C�Y�̃X�y�N�g����ό`
		for(j = 0;j < SFreq; j++)
		{
			noiseSpec[j][0] = 0.0;
			noiseSpec[j][1] = 0.0;
		}

		for(;j < MFreq; j++)
		{
			volume = waveSpec[j][0] * (0.5 - 0.5 * cos(PI * (j - SFreq) / (double)(MFreq - SFreq)));
			noiseSpec[j][0] *= volume;
			noiseSpec[j][1] *= volume;
		}
		for(;j < EFreq; j++)
		{
			volume = waveSpec[j][0] * (0.5 - 0.5 * cos(PI + PI * (j - MFreq) / (double)(EFreq - MFreq)));
			noiseSpec[j][0] *= volume;
			noiseSpec[j][1] *= volume;
		}

		for(;j < fftl/2+1; j++)
		{
			noiseSpec[j][0] = 0.0;
			noiseSpec[j][1] = 0.0;
		}
		
		noiseSpec[0][1] = 0.0;
		noiseSpec[fftl/2][1] = 0.0;

		//�tfft
		fft_execute(noise_i_fft);
		for(j = 0;j < fftl; j++) noiseBuff[j] /= fftl;
		
		//�����|����
	//	for(j = 0;j < fftl; j++) noiseBuff[j] *= 0.5 - 0.5*cos(2.0*PI*(double)j/(double)fftl);

		//�m�C�Y��������
		for(j = 0;j < fftl; j++)
		{
			noise[offset + j] += noiseBuff[j] * 0.2;
		}
	}
	
	//�m�C�Y������
	double noiseRatio = max(0.0, (double)(flag_B - 50) / 50.0);
	double waveRatio = 1 - noiseRatio;
	for(i = 0;i < xLen;i++) x[i] = x[i] * waveRatio + noise[i] * noiseRatio;

	//�㏈��
	fft_destroy_plan(noise_f_fft);
	fft_destroy_plan(noise_i_fft);
	free(noise);
	free(noiseData);
	free(noiseBuff);
	free(noiseSpec);
	free(waveSpec);
}

//O�t���O�i���̋����j
void Opening(double *f0, int tLen, int fs, fft_complex **waveSpecgram,int equLen, int fftl, int flag_O)
{
	int i, j;
	double opn = (double) flag_O / 100.0;
	int sFreq = (int)(fftl * 500 / fs);//������g��1
	int eFreq = (int)(fftl * 2000 / fs);//������g��2
	double sRatio = -10.0;//������g��1�̐U���{���f�V�x��
	double eRatio = 10.0;//������g��2�̐U���{���f�V�x��

	//���g�����Ƃ̉��ʃ}�b�v�쐬
	double volume;
	double *volumeMap;
	volumeMap = (double *)malloc(sizeof(double) * fftl/2+1);

	volume = pow(10, sRatio * opn / 20);
	for(j = 0;j < sFreq;j++)
	{	
		volumeMap[j] = volume;
	}
	for(;j < eFreq;j++)
	{
		volume = pow(10, ((0.5+0.5*cos(PI+PI/(eFreq-sFreq)*(j-sFreq)))*(eRatio-sRatio)+sRatio) * opn / 20);
		volumeMap[j] = volume;
	}
	volume = pow(10, eRatio * opn / 20);
	for(;j < fftl/2+1;j++)
	{
		volumeMap[j] = volume;
	}

	//���g�����Ƃ̉��ʂ�ύX
	int f0Frame;
	for(i = 0;i < equLen;i++)
	{
		f0Frame = max(0, min(tLen-1, (int)((double)((i+1) * fftl / 2) / fs * 1000 / FRAMEPERIOD + 0.5)));
		/* W-1 / unvoiced frames are valid for spectral opening. */
		for(j = 0;j < fftl/2+1;j++)
		{	
			waveSpecgram[i][j][0] *= volumeMap[j];
			waveSpecgram[i][j][1] *= volumeMap[j];
		}
	}

	free(volumeMap);
}

//b�t���O�i�q���i�������j�����j
void consonantAmp2(double *f0, double *volume, int tLen, int flag_b)
{
	int i;
	int frameLen = 5;//����������t���[�����i�O��j
	int addCount = 0;
	double addVolume = 0;
	double ratio = (double) flag_b / 20.0; //�{���@b=100 �̂Ƃ�5�{

	for(i = 0;i < min(tLen, frameLen+1); i++)
	{
		addCount++;
		addVolume += (f0[i] == 0) ? ratio : 0.0;
	}
	for(i = 0;i < tLen-1; i++)
	{
		volume[i] *= (addCount != 0) ? addVolume / addCount + 1.0 : 1.0;

		if(i >= frameLen)
		{
			addCount--;
			addVolume -= (f0[i-frameLen] == 0) ? ratio : 0.0;
		}
		if(i <= tLen-1-frameLen-1)
		{
			addCount++;
			addVolume += (f0[i+frameLen+1] == 0) ? ratio : 0.0;
		}
	}
}

//g�t���O�i�W�F���_�[�t�@�N�^�[���ǂ��j��K�p����
void gFactor(int pCount, int fftl, double **residualSpecgram, int *residualSpecgramLength, double gRatio)
{
	int i, j;
    double position;
	int sindex, eindex;
	int NewLength;

	for(i = 0; i < pCount-1; i++)
	{
		if(residualSpecgramLength[i] == 0.0) continue;

		NewLength = max(0, min(fftl-1, (int)(residualSpecgramLength[i] / gRatio + 0.5)));
		if (gRatio>1)
		{
			for(j = 0;j < NewLength;j++)
			{
				position = min((double)residualSpecgramLength[i]-1.0001, (double)(j * gRatio));
				sindex = (int)position;
				eindex = sindex + 1;
				residualSpecgram[i][j] = residualSpecgram[i][sindex] + 
					             (double)(residualSpecgram[i][eindex] - residualSpecgram[i][sindex]) * 
								 (double)(position - sindex);
			}
		}
		else
		{
			for(j = NewLength-1;j >= 0;j--)
			{
				position = min((double)residualSpecgramLength[i]-1.0001, (double)(j * gRatio));
				sindex = (int)position;
				eindex = sindex + 1;
				residualSpecgram[i][j] = residualSpecgram[i][sindex] + 
					             (double)(residualSpecgram[i][eindex] - residualSpecgram[i][sindex]) * 
								 (double)(position - sindex);
			}
		}
		residualSpecgramLength[i] = NewLength;
	}
}

//g�t���O�ɂ��ω������m�C�Y�����̎�����␳�iF0�������ɍ��킹��j
//�m�C�Y������F0��0.0�ł͂Ȃ��Ȃ邽�߁AsynthesisPt101�̒��O�Ɏ��s����
void f0FixG(double *f0, int tLen2, double gRatio)
{
	int i;
	for(i = 0;i < tLen2;i++)
	{
		if(f0[i] == 0.0)
		{
			f0[i] = DEFAULT_F0 * gRatio;
		}
	}
}

double FrqToPit(double Frq)
{
	return log(Frq / 220) * 1.44269504088896 * 1200 + 5700;
}

//A�t���O�i�s�b�`�ω��ɍ��킹�ĉ��ʂ��C���j
void autoVolume(double *f0, int tLen, int fs, double *volume, int flag_A)
{
	int i;
	
	if(flag_A == 0)
	{
		for(i = 0;i < tLen; i++) volume[i] = 1.0;
		return;
	}

	double AutoPow;
	for(i = 0;i < tLen-1; i++)
	{
		if(f0[i] == 0.0)
		{
			volume[i] = 1.0;	
			continue;
		}

		if (f0[i+1] != 0.0)	
		{
			AutoPow = (FrqToPit(f0[i+1]) - FrqToPit(f0[i])) * (441 / (fs * FRAMEPERIOD)) * flag_A; 
			volume[i] = min(1.2, pow(2, AutoPow * 1));

			continue;
		}

		if(i > 0)
		{
			if(f0[i-1] != 0.0)
			{
				volume[i] = volume[i-1];
				continue;
			}
		}
		volume[i] = 1.0;
	}
	if(f0[tLen-1] != 0.0 && f0[tLen-2] != 0.0) volume[tLen-1] = volume[tLen-2];
}

/*
 * Reference-pitch source for the melody clock.
 *   0 = ignore .frq; keep the historical fixed DEFAULT_F0 reference
 *   1 = read the whole .frq curve and use it frame by frame
 *   2 = read only the .frq median and use it as one global reference
 * Default is 0 so a render without the flag keeps the old pitch feel.
 */
static int getFrqReferenceMode(int argc, char **argv)
{
	int mode = 0;
	if(argc > 5 && argv != NULL && argv[5] != NULL)
	{
		char *flag = argv[5];
		for(int i = 0; flag[i] != '\0' && flag[i + 1] != '\0'; i++)
		{
			if(flag[i] == 'f' && flag[i + 1] == 'q')
			{
				char *end = NULL;
				long value = strtol(flag + i + 2, &end, 10);
				if(end != flag + i + 2) mode = (int)value;
				break;
			}
		}
	}
	if(mode < 0) mode = 0;
	if(mode > 2) mode = 2;
	return mode;
}

/*
 * Try to read a .frq sidecar for the source sample and return its median
 * frequency. This is the sample's actual pitch, used as the melody-follow
 * clock reference instead of the DEFAULT_F0 constant. Returns 0.0 when no
 * usable .frq exists, in which case synthesis keeps the historical fixed
 * reference and nothing else changes.
 */
static double loadSampleReferenceF0(const char *wavPath)
{
    char frqPath[4096];
    FrqData frq;
    double *values;
    int count = 0;
    double median = 0.0;

    if(wavPath == NULL ||
       !findFrqForWav(wavPath, frqPath, (int)sizeof(frqPath)) ||
       !loadFrqFile(frqPath, &frq))
    {
        return 0.0;
    }

    values = (double *)malloc(sizeof(double) * (size_t)max(1, frq.frameCount));
    if(values == NULL)
    {
        freeFrqData(&frq);
        return 0.0;
    }

    for(int i = 0; i < frq.frameCount; i++)
    {
        /*
         * Keep only plausible voiced pitches. The lower bound matters:
         * some .frq generators write a fixed low placeholder (e.g. 55 Hz)
         * into unvoiced frames instead of zero, which would otherwise
         * dominate the median and poison the reference.
         */
        if(frq.frequency[i] >= 80.0 && frq.frequency[i] <= 1200.0)
            values[count++] = frq.frequency[i];
    }

    if(count >= 8)
    {
        int middle = count / 2;
        /* Small insertion sort: frq frame counts are modest (a few k). */
        for(int i = 1; i < count; i++)
        {
            double v = values[i];
            int j = i - 1;
            while(j >= 0 && values[j] > v)
            {
                values[j + 1] = values[j];
                j--;
            }
            values[j + 1] = v;
        }
        median = (count % 2 == 1) ? values[middle] :
            0.5 * (values[middle - 1] + values[middle]);
    }

    free(values);
    freeFrqData(&frq);
    return median;
}

/*
 * Load the full .frq pitch curve and hand it to synthesis for per-frame
 * reference lookup. Also computes the median used as the scalar fallback.
 */
static void loadSampleFrqCurve(const char *wavPath, int cropStartSamples,
                               int fs, double framePeriodMs)
{
    char frqPath[4096];
    FrqData frq;
    double median = loadSampleReferenceF0(wavPath);
    setSampleReferenceF0(median);
    if(median <= 0.0) return;

    if(!findFrqForWav(wavPath, frqPath, (int)sizeof(frqPath)) ||
       !loadFrqFile(frqPath, &frq))
    {
        return;
    }

    setSampleFrqCurve(frq.frequency, frq.frameCount, frq.samplesPerFrame,
        max(1, (int)(framePeriodMs * fs / 1000.0 + 0.5)), cropStartSamples);
    freeFrqData(&frq);
}

static int getLoudnessNormalizationFlag(int argc, char **argv)
{
	int flag_P = 0;
	if(argc > 5 && argv != NULL && argv[5] != NULL)
	{
		char *cp = strchr(argv[5], 'P');
		if(cp != NULL)
		{
			sscanf(cp + 1, "%d", &flag_P);
			flag_P = max(0, min(100, flag_P));
		}
	}
	return flag_P;
}

static double calculateActiveRms(const double *signal, int length,
                                 double threshold)
{
	if(signal == NULL || length <= 0)
		return 0.0;

	double energy = 0.0;
	int count = 0;
	for(int i = 0; i < length; i++)
	{
		if(fabs(signal[i]) >= threshold)
		{
			energy += signal[i] * signal[i];
			count++;
		}
	}
	return count > 0 ? sqrt(energy / (double)count) : 0.0;
}

/*
 * P is an optional, approximate loudness normalizer. The original
 * resampler already applies a conservative peak scaling to every note, so
 * a plain extra gain would be cancelled by that scaling. P therefore moves
 * the active RMS toward a common target and permits a little more peak
 * headroom. P0 preserves the historical output path.
 */
static void applyLoudnessNormalization(double *signal, int length,
                                        double volume, int strength)
{
	if(signal == NULL || length <= 0 || strength <= 0 ||
	   volume <= 0.0)
		return;

	double peak = 0.0;
	for(int i = 0; i < length; i++)
		peak = max(peak, fabs(signal[i]));
	if(peak <= 1.0e-9)
		return;

	double threshold = peak * 0.05;
	double activeRms = calculateActiveRms(signal, length, threshold);
	if(activeRms <= 1.0e-9)
		return;

	/*
	 * The baseline output peak is 0.5 * volume. A target RMS of 0.15 *
	 * volume is deliberately conservative: it raises thin/noisy notes
	 * without trying to make every note as loud as a clipped square wave.
	 */
	double targetRms = 0.15 * volume;
	double desiredGain = targetRms / activeRms;
	desiredGain = max(0.35, min(3.0, desiredGain));
	double amount = (double)strength / 100.0;
	double gain = exp(log(desiredGain) * amount);
	for(int i = 0; i < length; i++)
		signal[i] *= gain;

	/*
	 * Keep the output below a safe limit. The limit grows with P so the
	 * normalizer can actually make a low-crest-factor note louder, while
	 * still leaving headroom for OpenUtau's later mixing stage.
	 */
	double safePeak = volume * (0.5 + 0.45 * amount);
	double newPeak = 0.0;
	for(int i = 0; i < length; i++)
		newPeak = max(newPeak, fabs(signal[i]));
	if(newPeak > safePeak && newPeak > 1.0e-9)
	{
		double limiterGain = safePeak / newPeak;
		for(int i = 0; i < length; i++)
			signal[i] *= limiterGain;
	}
}

int main(int argc, char *argv[])
{
	int i;

	double *x,*f0,*t,*y;
	double **residualSpecgram;
	int *residualSpecgramLength;
	int *residualSpecgramIndex;
	int pCount;
	int fftl;

	int signalLen;
	int tLen;

	if(argc < 3) 
	{
		printf("error: �����̐����s���ł��D\n");
		return 0;
	}

	/*
	printf("argc:%d\n", argc);
	for(i = 0;i < argc-1;i++)
		printf("%s\n", argv[i]);
	//*/

	//Flags�Ǎ�
	char *cp;
	int flag_B = 50;//BRE�i���j����
	if(argc > 5 && (cp = strchr(argv[5],'B')) != 0)
	{
		sscanf(cp+1, "%d", &flag_B);
		flag_B = max(0, min(100, flag_B));
	}

	int flag_b = 0;//�q���i�������j�̋���
	if(argc > 5 && (cp = strchr(argv[5],'b')) != 0)
	{
		sscanf(cp+1, "%d", &flag_b);
		flag_b = max(0, min(100, flag_b));
	}

	int flag_t = 0;//t�t���O
	if(argc > 5 && (cp = strchr(argv[5],'t')) != 0)
	{
		sscanf(cp+1, "%d", &flag_t);
	}

	double flag_g = 0.0;//g�t���O
	double gRatio;
	if(argc > 5 && (cp = strchr(argv[5],'g')) != 0)
	{
		sscanf(cp+1, "%lf", &flag_g);
		if (flag_g>100) flag_g = 100;
		if (flag_g<-100) flag_g= -100;
	}
	gRatio = pow(10, -flag_g / 200);

	double flag_W = 0.0; // W flag: -1 no analysis, 0 live DIO, 50-1000 fixed Hz (legacy 1-49 aliases W0)
	int hasFlag_W = 0;
	if(argc > 5 && (cp = strchr(argv[5],'W')) != 0)
	{
		hasFlag_W = 1;
		sscanf(cp+1, "%lf", &flag_W);
		if (flag_W > 1000) flag_W = 1000;
		/* Legacy W1-W49: random f0 jitter was removed; keep old live-DIO behavior. */
		if (flag_W > 0 && flag_W < 50) flag_W = 0;
		if (flag_W < 0) flag_W = -1;
	}
	if(!hasFlag_W) flag_W = -1;
	int flag_d = 5;//�Ǝ��t���O�@DIO��F0���͌��ʂ�LPF�������� 0~20 def 5
//	if(argc > 5 && (cp = strchr(argv[5],'d')) != 0) //�f�t�H���g����ύX����K�v�������Ɗ������̂łƂ肠��������
//	{
//		sscanf(cp+1, "%d", &flag_d);
//		flag_d = max(0, min(20, flag_d));
//	}

	int flag_A = 0;//�Ǝ��t���O�@�s�b�`�ω��ɍ��킹�ĉ��ʂ��C��
	if(argc > 5 && (cp = strchr(argv[5],'A')) != 0)
	{
		sscanf(cp+1, "%d", &flag_A);
		flag_A = max(0, min(100, flag_A));
	}

	int flag_O = 0;//�Ǝ��t���O�@���̋���
	if(argc > 5 && (cp = strchr(argv[5],'O')) != 0)
	{
		sscanf(cp+1, "%d", &flag_O);
		flag_O = max(-100, min(100, flag_O));
	}

	int flag_e = 0;//�Ǝ��t���O�@�����L�΂����@��ύX����@�f�t�H���g�̓��[�v�������A�w�肷���UTAU�Ɠ����悤�Ɉ����L�΂�
	if(argc > 5 && argv[5] != NULL)
	{
		for(int flagIndex = 0; argv[5][flagIndex] != '\0'; flagIndex++)
		{
			if(argv[5][flagIndex] == 'e' &&
			   (flagIndex == 0 || argv[5][flagIndex - 1] != 'h'))
			{
				flag_e = 1;
				break;
			}
		}
	}
	int flag_P = getLoudnessNormalizationFlag(argc, argv);



	FILE *fp;

	int offset;
	int edLengthMsec;
	offset = atoi(argv[6]);
	edLengthMsec = atoi(argv[9]);
	int stp = offset;
	int offsetBeforeWavread = offset;

	int fs, nbit;
//	x = wavread(argv[1], &fs, &nbit, &signalLen);
	x = wavread(argv[1], &fs, &nbit, &signalLen, &offset, &edLengthMsec);

	if(x == NULL)
	{
		printf("error: �w�肳�ꂽ�t�@�C���͑��݂��܂���D\n");
		return 0;
	}

	setHarmonicSource(x, signalLen, fs, offset);

	/*
	 * The .frq sidecar is optional.  fq selects how much of it is trusted:
	 * 0 keeps the fixed DEFAULT_F0 reference that earlier builds used,
	 * 1 follows the whole curve per frame, 2 uses only its median.
	 */
#ifndef TN_IGNORE_FRQ
	/* Define TN_IGNORE_FRQ at build time to skip all .frq reading and keep the
	 * historical fixed DEFAULT_F0 reference (useful for A/B against frq builds). */
	int cropStartSamples = max(0, (offsetBeforeWavread - 100) * fs / 1000);
	int frqMode = getFrqReferenceMode(argc, argv);
	if(frqMode == 1)
		loadSampleFrqCurve(argv[1], cropStartSamples, fs, FRAMEPERIOD);
	else if(frqMode == 2)
		setSampleReferenceF0(loadSampleReferenceF0(argv[1]));
#endif

	printf("File information\n");
	printf("Sampling : %d Hz %d Bit\n", fs, nbit);
	printf("Length %d [sample]\n", signalLen);
	printf("Length %f [sec]\n", (double)signalLen/(double)fs);

	// F0�͉��T���v�������邩�����O�Ɍv�Z����D
	tLen = getSamplesForDIO(fs, signalLen, FRAMEPERIOD);
	f0 = (double *)malloc(sizeof(double)*tLen);
	t  = (double *)malloc(sizeof(double)*tLen);
	// f0 estimation by DIO
	DWORD elapsedTime;
	
	if(flag_W == 0)//F�t���O�@f0 �����ݒ�
	{
		printf("\nAnalysis\n");
		elapsedTime = timeGetTime();

		dio(x, signalLen, fs, FRAMEPERIOD, t, f0);
		printf("DIO: %d [msec]\n", timeGetTime() - elapsedTime);


//		F0ToFile(f0, tLen);
		//F0��LPF  
		if (flag_d !=0)
		{
			f0Lpf(f0, tLen, flag_d);
		}
//		F0ToFile(f0, tLen);

	}
	else
	{
		for(i = 0;i < tLen;i++)
		{
			f0[i] = (flag_W == -1) ? 0.0 : flag_W;
			t[i] = (double)i * FRAMEPERIOD/1000.0;
		}
	}
	
	fftl = getFFTLengthForStar(fs);

	// ��������w�W�̕���
	elapsedTime = timeGetTime();
	residualSpecgramIndex = (int *)malloc(sizeof(int) * tLen);

	pCount = pt101(x, signalLen, fs, t, f0, &residualSpecgram, &residualSpecgramLength, residualSpecgramIndex);
	printf("PLATINUM: %d [msec]\n", timeGetTime() - elapsedTime);

//Flag_g�K�p
	if(flag_g != 0)
	{
		 gFactor(pCount, fftl, residualSpecgram, residualSpecgramLength, gRatio);
	}

	//����������
	PulseResidualWindow(residualSpecgram, residualSpecgramLength, pCount);

	// ���Ԓ��̐L�k
	int lengthMsec, stLengthMsec, /*edLengthMsec,*/ inputLengthMsec;
	double velocity;
	double vRatio;

	inputLengthMsec = (int)(tLen*FRAMEPERIOD);//�����̎g�p�\�Ȓ���
	lengthMsec = atoi(argv[7]);               //�v����
	stLengthMsec = atoi(argv[8]);             //�q����
	velocity = (double)atoi(argv[4]);         //�q�����x 
	vRatio = pow(2.0, (1.0 - (velocity / 100.0))); //�q���L�k��

	// ����p�����^�̃������m��
	double *fixedF0;
	int *fixedResidualSpecgramIndex;
	double *fixedVolume;         //�t���[���P�ʂ̃{�����[��

	int tLen2;

    tLen2 = (int)(0.5+(double)(lengthMsec  )/FRAMEPERIOD);

	fixedF0					= (double *) malloc(sizeof(double)   * tLen2);
	fixedResidualSpecgramIndex	= (int *) malloc(sizeof(int) * tLen2);
	fixedVolume	= (double *) malloc(sizeof(double) * tLen2);

	// �ŏI�g�`�̃������m��
	int signalLen2;
	signalLen2 = (int)((lengthMsec       )/1000.0*(double)fs);
	y  = (double *)malloc(sizeof(double)*signalLen2);
	for(i = 0;i < signalLen2;i++) y[i] = 0.0;
//	printf("length:%d, %f\n",signalLen2, (double)signalLen2/(double)fs*1000.0);
//	printf("%d, %d, %d\n",lengthMsec, offset, fs);


	// �����̑O��F0�̑��� (����)
	equalizingPicth(f0, tLen, argv[3], atoi(argv[11]), flag_t );

	//���ԐL�k
	int os, st, ed;
	os = offset;
	st = stLengthMsec + offset;
	ed = inputLengthMsec - edLengthMsec;

	/*
	 * A long note repeats the loop region many times.  If that region
	 * still holds the attack glide, every wrap drops the pitch back to
	 * the bottom of the glide, and the note develops a repeating "b".
	 * Loop the steady part of the sample instead, when there is one and
	 * the note really loops.
	 */
#if TN_STABLE_LOOP
	{
		int headMs = st - os;
		int loopMs = ed - st;
		int steadyStart = -1, matchedStart = -1, matchedEnd = -1;
		if(loopMs > 0 && lengthMsec > headMs + 2 * loopMs)
		{
			int moved = 0;
#if TN_STABLE_LOOP_STEADY
			if(findSteadyLoopStart(x, signalLen, fs, st, ed, &steadyStart) &&
			   steadyStart > st)
			{
				st = steadyStart;
				setStableLoopEnabled(1);
				moved = 1;
			}
#endif
			/* Only one of the two heuristics may move the bounds: when both
			 * run, the matched-region result silently overrides the steady
			 * start and the loop ends up on a boundary that is neither
			 * steady nor matched. */
#if TN_STABLE_LOOP_MATCH
			if(!moved && findMatchedLoopRegion(x, signalLen, fs, st, ed,
				&matchedStart, &matchedEnd))
			{
				st = matchedStart;
				ed = matchedEnd;
				setStableLoopEnabled(1);
				moved = 1;
			}
#else
			(void)matchedStart; (void)matchedEnd;
#endif
#ifdef TN_STABLE_LOOP_DEBUG
			fprintf(stderr, "[stable] lenMs=%d os=%d loopMs=%d -> st=%d ed=%d "
				"steady=%d matched=%d..%d moved=%d\n",
				lengthMsec, os, loopMs, st, ed, steadyStart,
				matchedStart, matchedEnd, moved);
#endif
		}
	}
#endif

	int loopStartFrameHint = -1;
	int loopEndFrameHint = -1;
	int loopOsFrame = os / (int)FRAMEPERIOD;
	int loopStFrame = st / (int)FRAMEPERIOD;
	int loopEdFrame = min(ed / (int)FRAMEPERIOD, tLen - 1);
	int loopForwardLength = loopEdFrame - loopStFrame - 2;
	int preLoopFrameCount = (int)((loopStFrame - loopOsFrame) * vRatio + 0.5);
	setHarmonicOutputBoundary((int)(stLengthMsec * vRatio + 0.5));
	if(loopForwardLength >= 2 && preLoopFrameCount >= 0 &&
	   preLoopFrameCount < tLen2)
	{
		loopStartFrameHint = preLoopFrameCount;
		loopEndFrameHint = min(tLen2,
			loopStartFrameHint + loopForwardLength);
		if(loopEndFrameHint - loopStartFrameHint < 2)
		{
			loopStartFrameHint = -1;
			loopEndFrameHint = -1;
		}
	}
	tLen2 = stretchTime(f0, tLen, fftl, residualSpecgramIndex, 
			fixedF0, tLen2, fixedResidualSpecgramIndex,
			os/(int)FRAMEPERIOD, st/(int)FRAMEPERIOD, min(ed/(int)FRAMEPERIOD, tLen-1),
			lengthMsec, vRatio, flag_e);

	//�s�b�`�x���h�K�p world4utau�̏����𗬗p
	int *pit = NULL;
	double tempo = 120;
	int pLen = tLen2;
	int pStep = 256;
	if (argc > 13) 	
	{
		cp = argv[12];
		sscanf(cp + 1, "%lf", &tempo);
		pStep = (int)(60.0 / 96.0 / tempo * fs + 0.5);
		pLen = signalLen2 / pStep + 1;
		pit = (int*)malloc((pLen+1) * sizeof(int) );
		memset(pit, 0, (pLen+1) * sizeof(int));
		decpit(argv[13], pit, pLen);
	}
	else
	{
		pit = (int*)malloc((pLen+1) * sizeof(int));
		memset(pit, 0, (pLen+1) * sizeof(int));
	}

	double tmo;
	double u;
	int m;
	for (i = 0; i < tLen2; i++)
  	{
		tmo = FRAMEPERIOD * i;
		u = tmo * 0.001 * fs / pStep;
		m = (int)floor(u);
		u -= m;
		if (m >= pLen) m = pLen - 1;
		fixedF0[i] *= pow(2, (pit[m] * (1.0 - u) + pit[m + 1] * u) / 1200.0);
	}
//	createFinalPitch(fixedF0, tLen2, pitchBend, bLen, signalLen2, offset, fs, tempo);

	//W�t���O�̃s�b�`�m�C�Y�@�@�f�X�{�C�X����ژ_�񂾂����܂������Ȃ�
	//A�t���O�K�p
	autoVolume(fixedF0, tLen2, fs, fixedVolume, flag_A);

	//b�t���O
	if(flag_b != 0)
	{
		consonantAmp2(fixedF0, fixedVolume, tLen2, flag_b);
	}

	//g�t���O�ɂ��s�����ƂȂ����������̎�����F0�̂��܂����킹��
	double fixedDefault_f0 = DEFAULT_F0 * gRatio;

	// ����
	printf("\nSynthesis\n");
	elapsedTime = timeGetTime();
	synthesisPt101(fixedDefault_f0, fixedF0, tLen2, residualSpecgram, residualSpecgramLength, fixedResidualSpecgramIndex,
		fixedVolume, loopStartFrameHint, loopEndFrameHint,
		fftl, FRAMEPERIOD, fs, y, signalLen2);

	printf("WORLD: %d [msec]\n", timeGetTime() - elapsedTime);

	//�C�R���C�W���O
	int equfftL = 1024;//�C�R���C�U�[��fft��
	int equLen = (signalLen2 / (equfftL/2)) - 1; //�J��Ԃ���
	fft_complex **waveSpecgram;  //�X�y�N�g��
	waveSpecgram = (fft_complex **)malloc(sizeof(fft_complex *) * equLen);
	for(i = 0;i < equLen;i++) waveSpecgram[i] = (fft_complex *)malloc(sizeof(fft_complex) * (equfftL/2+1));

	//�X�y�N�g���쐬
	if(flag_B > 50 || flag_O != 0)
	{
		createWaveSpec(y, signalLen2, equfftL, equLen, waveSpecgram);
	}

	//���̋���
	if(flag_O != 0)
	{
		Opening(fixedF0, tLen2, fs, waveSpecgram, equLen, equfftL, flag_O);
	}

	//�C�R���C�Y���ʂ�g�`�ɔ��f
	if(flag_O != 0)
	{
		rebuildWave(y, signalLen2, equfftL, equLen, waveSpecgram);
	}

	//�m�C�Y
	if(flag_B > 50)
	{
		 breath2(fixedF0, tLen2, fs, y, signalLen2, waveSpecgram, equLen, equfftL, flag_B);
	}

	// �I�t�Z�b�g�̐ݒ�
//	signalLen2 = (int)((lengthMsec)/1000.0*(double)fs);

	// �t�@�C���̏����o�� (���e�ɂ͊֌W�Ȃ���)
	char header[44];
	short *output;
	double maxAmp;
	output = (short *)malloc(sizeof(short) * signalLen2);
 
	// �U���̐��K��
	maxAmp = 0.0;
	double volume;
	volume = (double)atoi(argv[10]) / 100.0;
	for(i = 0;i < signalLen2;i++) maxAmp = maxAmp < fabs(y[i]) ? fabs(y[i]) : maxAmp;
	if(maxAmp > 1.0e-12)
	{
		double baseGain = 0.5 * volume / maxAmp;
		for(i = 0;i < signalLen2;i++) y[i] *= baseGain;
		applyLoudnessNormalization(y, signalLen2, volume, flag_P);
		for(i = 0;i < signalLen2;i++)
			output[i] = (short)(32768.0 * y[i]);
	}
	else
	{
		for(i = 0;i < signalLen2;i++) output[i] = 0;
	}

	fp = fopen(argv[1], "rb");
size_t result =
	fread(header, sizeof(char), 22, fp);
assert(result == 22);
	fclose(fp);

	*((short int*)(&header[22])) = 1;		//channels	 	2 	�`�����l����
	*((int*)(&header[24])) = fs;			//samplerate 	4 	�T���v����/�b
	*((int*)(&header[28])) = fs * nbit / 8;	//bytepersec 	4 	�o�C�g��/�b
	*((short int*)(&header[32])) = nbit / 8;//blockalign 	2 	�o�C�g��/�u���b�N
	*((short int*)(&header[34])) = nbit;	//bitswidth 	2 	�r�b�g��/�T���v��

	header[36] = 'd'; header[37] = 'a'; header[38] = 't'; header[39] = 'a';

	fp = fopen(argv[2],"wb");
	fwrite(header, sizeof(char), 44, fp);
	fwrite(output, sizeof(short), signalLen2, fp);
	fseek(fp, 40, SEEK_SET);
	signalLen2*=2;
	fwrite(&signalLen2, sizeof(int), 1, fp);
	fclose(fp);
	free(output);

	free(pit);
	free(x); free(t); free(f0); free(fixedF0); free(y);
	for(i = 0;i < pCount;i++)
	{
		free(residualSpecgram[i]);
	}
	free(residualSpecgram); 
	free(fixedResidualSpecgramIndex);
	free(fixedVolume);
	free(residualSpecgramIndex); 
	free(residualSpecgramLength); 

	for(i = 0;i < equLen;i++) free(waveSpecgram[i]);
	free(waveSpecgram);

	printf("complete.\n");

	return 0;
}
