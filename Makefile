CXX ?= g++
CXXFLAGS ?= -std=c++20 -Wall -Wextra -pedantic -Isrc
LDLIBS ?= -lportaudio -lpthread

SOURCES := $(wildcard src/*.cpp)
TARGET := voice-input-daemon

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SOURCES)
	$(CXX) $(CXXFLAGS) $(SOURCES) $(LDLIBS) -o $(TARGET)

clean:
	rm -f $(TARGET)
