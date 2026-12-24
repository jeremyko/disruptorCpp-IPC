CXX = g++
CXXFLAGS += -Wall -std=c++11 -g -O2


LIBS += -lpthread

SRCS = bench_strategy.cpp ../../shared_mem_manager.cpp ../../ring_buffer_on_shmem.cpp
HEADERS = $(wildcard ../../*.hpp)
OBJECTS = $(SRCS:.cpp=.o)
TARGET = bench_strategy

$(TARGET) : $(OBJECTS)
	$(CXX) -o $(TARGET) $(OBJECTS) $(LIBS)

$(OBJECTS) : $(HEADERS)

all: $(TARGET)

clean :
	rm -f $(OBJECTS) $(TARGET)

.PHONY: all clean
