REPO_OBJS = dio.o frq.o matlabfunctions.o platinum.o star.o synthesis_w1.o test.o fft.o wavread.o pitch_shift_rb.o
WORLD_OBJS = w1_common.o w1_fft.o w1_matlabfunctions.o w1_cheaptrick.o w1_d4c.o w1_harvest.o w1_synthesis.o
OBJS = $(REPO_OBJS) $(WORLD_OBJS) ../vendor/rubberband-3.3.0/single/RubberBandSingle.o
CXX = g++
CFLAGS = -O2 -msse3 -std=c++11
INCLUDES = -I. -I../vendor/rubberband-3.3.0 -I../vendor/world/src
LIBS =

tn_fndScream : $(OBJS) fft.h mmsystem.h windows.h wavread.h world.h
	$(CXX) -static -o $@ $(OBJS) $(LIBS) $(CFLAGS)

.cpp.o:
	$(CXX) $(CFLAGS) $(INCLUDES) -c $<

w1_%.o: ../vendor/world/src/%.cpp ../vendor/world/src/world/*.h
	$(CXX) $(CFLAGS) $(INCLUDES) -Wno-unused-variable -c $< -o $@

../vendor/rubberband-3.3.0/single/RubberBandSingle.o: ../vendor/rubberband-3.3.0/single/RubberBandSingle.cpp
	$(CXX) $(CFLAGS) -I../vendor/rubberband-3.3.0 -I../vendor/rubberband-3.3.0/src -c $< -o $@

clean:
	rm tn_fndScream $(OBJS)
