# kws-detector. RKNN=1 adds the NPU backend (needs rknn-runtime's headers and librknnmrt).
CFLAGS ?= -O2
CFLAGS += -Wall -Wextra -std=gnu11
LDLIBS += -lm
ifeq ($(RKNN),1)
CPPFLAGS += -DHAVE_RKNN
LDLIBS += -lrknnmrt
endif
kws-detector: kws-detector.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $< $(LDLIBS)
clean:
	rm -f kws-detector
.PHONY: clean
