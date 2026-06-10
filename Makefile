CXX      ?= clang++
CXXFLAGS ?= -O2 -g -std=c++17 -Wall -Wextra -Wno-unused-parameter

# locate GLFW via pkg-config, falling back to the Homebrew prefix
GLFW_CFLAGS := $(shell pkg-config --cflags glfw3 2>/dev/null)
GLFW_LIBS   := $(shell pkg-config --libs glfw3 2>/dev/null)
ifeq ($(strip $(GLFW_LIBS)),)
  BREW_GLFW   := $(shell brew --prefix glfw 2>/dev/null)
  GLFW_CFLAGS := -I$(BREW_GLFW)/include
  GLFW_LIBS   := -L$(BREW_GLFW)/lib -lglfw
endif

CXXFLAGS += $(GLFW_CFLAGS)
LDLIBS    = $(GLFW_LIBS) -lpthread

SRC := $(wildcard src/*.cpp)
OBJ := $(SRC:src/%.cpp=build/%.o)
DEP := $(OBJ:.o=.d)
BIN := mc

all: $(BIN)

$(BIN): $(OBJ)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDLIBS)

build/%.o: src/%.cpp | build
	$(CXX) $(CXXFLAGS) -MMD -MP -c -o $@ $<

build:
	mkdir -p build

clean:
	rm -rf build $(BIN)

-include $(DEP)

.PHONY: all clean
