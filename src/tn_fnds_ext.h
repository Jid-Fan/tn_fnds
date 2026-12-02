#ifndef TN_FNDS_EXT_H
#define TN_FNDS_EXT_H

typedef struct
{
    int samplesPerFrame;
    double averageF0;
    int frameCount;
    double *frequency;
    double *auxiliary;
} FrqData;

int loadFrqFile(const char *path, FrqData *data);
void freeFrqData(FrqData *data);
int findFrqForWav(const char *wavPath, char *frqPath, int frqPathLength);

void setMelodyF0Control(double *melodyF0, int tLen, int strength);
void setSampleReferenceF0(double f0);
void setSampleFrqCurve(const double *freq, int count, int samplesPerFrame,
                       int framePeriodSamples, int cropStartSamples);
void setHarmonicSource(const double *source, int length, int fs,
                       int boundaryMs);
void setHarmonicOutputBoundary(int boundaryMs);

/*
 * Set when the note loops a steady part of the sample, so synthesis can
 * blend the wrap instead of letting the step show.
 */
void setStableLoopEnabled(int enabled);
int getStableLoopEnabled(void);

#endif
