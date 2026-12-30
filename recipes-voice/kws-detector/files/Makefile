# kws-detector. RKNN=1 adds the NPU backend (needs rknn-runtime's headers and librknnmrt); ALSA=1 the capture device
# as a source (--alsa, needs alsa-lib).
CFLAGS ?= -O2
CFLAGS += -Wall -Wextra -std=gnu11
LDLIBS += -lm
ifeq ($(ALSA),1)
CPPFLAGS += -DHAVE_ALSA
LDLIBS += -lasound
endif
ifeq ($(RKNN),1)
CPPFLAGS += -DHAVE_RKNN
LDLIBS += -lrknnmrt
endif
kws-detector: kws-detector.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $< $(LDLIBS)
clean:
	rm -f kws-detector
.PHONY: clean
