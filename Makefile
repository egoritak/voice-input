CXX ?= g++
CXXFLAGS ?= -std=c++20 -Wall -Wextra -pedantic -Isrc
X11_LIB ?= /lib/x86_64-linux-gnu/libX11.so.6
XEXT_LIB ?= /lib/x86_64-linux-gnu/libXext.so.6
LDLIBS ?= -lportaudio -lpthread $(X11_LIB) $(XEXT_LIB)

SOURCES := $(wildcard src/*.cpp)
TARGET := voice-input-daemon

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SOURCES)
	$(CXX) $(CXXFLAGS) $(SOURCES) $(LDLIBS) -o $(TARGET)

clean:
	rm -f $(TARGET)
