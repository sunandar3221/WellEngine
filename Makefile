CXX := g++
OPTFLAGS := -O3 -march=native -flto
CXXFLAGS := -std=c++20 $(OPTFLAGS) -DNDEBUG -Wall -Wextra -Wno-unused-parameter -pthread -MMD -MP
LDFLAGS :=
TARGET := wellengine
SRCS := $(wildcard src/*.cpp)
OBJS := $(SRCS:.cpp=.o)
DEPS := $(OBJS:.o=.d)

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

src/%.o: src/%.cpp
	$(CXX) $(CXXFLAGS) -c -o $@ $<

android:
	./scripts/build_android.sh

trainer:
	$(CXX) -std=c++20 -O3 -march=native -DNDEBUG -Wall -Wextra -pthread -o train_nnue train_nnue.cpp

-include $(DEPS)

clean:
	rm -f $(OBJS) $(DEPS) $(TARGET) wellengine-android-*

.PHONY: all clean android trainer
