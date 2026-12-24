CXX = g++
CXXFLAGS += -Wall -std=c++11 -g -O2

#CXXFLAGS+= -DDEBUG_READ

LIBS += -lpthread

SRCS = consumer.cpp ../../shared_mem_manager.cpp ../../ring_buffer_on_shmem.cpp
HEADERS = $(wildcard ../../*.hpp)
OBJECTS = $(SRCS:.cpp=.o)
TARGET = consumer

$(TARGET) : $(OBJECTS)
	$(CXX) -o $(TARGET) $(OBJECTS) $(LIBS)

$(OBJECTS) : $(HEADERS)

all: $(TARGET)

clean :
	rm -f $(OBJECTS) $(TARGET)

.PHONY: all clean
