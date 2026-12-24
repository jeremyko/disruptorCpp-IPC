CXX = g++
CXXFLAGS += -Wall -std=c++11 -g -O2


LIBS += -lpthread

SRCS = regression_test.cpp ../../shared_mem_manager.cpp ../../ring_buffer_on_shmem.cpp
HEADERS = $(wildcard ../../*.hpp)
OBJECTS = $(SRCS:.cpp=.o)
TARGET = regression_test

$(TARGET) : $(OBJECTS)
	$(CXX) -o $(TARGET) $(OBJECTS) $(LIBS)

$(OBJECTS) : $(HEADERS)

all: $(TARGET)

clean :
	rm -f $(OBJECTS) $(TARGET)

test: $(TARGET)
	./$(TARGET)

.PHONY: all clean test
