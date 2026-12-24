CXX = g++
CXXFLAGS += -Wall -std=c++11 -g -O2

#CXXFLAGS += -DDEBUG_PRINTF
#CXXFLAGS += -DDEBUG_READ
#CXXFLAGS += -DDEBUG_WRITE

LIBS += -lpthread

SRCS = inter_thread_test.cpp ../../shared_mem_manager.cpp ../../ring_buffer_on_shmem.cpp
HEADERS = $(wildcard ../../*.hpp)
OBJECTS = $(SRCS:.cpp=.o)
TARGET = inter_thread_test

$(TARGET) : $(OBJECTS)
	$(CXX) -o $(TARGET) $(OBJECTS) $(LIBS)

$(OBJECTS) : $(HEADERS)

all: $(TARGET)

clean :
	rm -f $(OBJECTS) $(TARGET)

.PHONY: all clean
