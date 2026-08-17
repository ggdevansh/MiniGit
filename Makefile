CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Iinclude
LDLIBS   ?= -lz

SRC  := src/sha1.cpp src/object.cpp src/tree.cpp src/commit.cpp src/index.cpp \
        src/diff.cpp src/merge.cpp src/main.cpp
TEST := tests/tests.cpp

all: mygit

mygit: $(SRC)
	$(CXX) $(CXXFLAGS) $(SRC) -o $@ $(LDLIBS)

# The test binary reuses main.cpp for its command implementations but suppresses
# its main() via MYGIT_NO_MAIN.
mygit_tests: $(SRC) $(TEST)
	$(CXX) $(CXXFLAGS) -DMYGIT_NO_MAIN $(SRC) $(TEST) -o $@ $(LDLIBS)

test: mygit mygit_tests
	./mygit_tests
	./test.sh

clean:
	rm -f mygit mygit_tests

.PHONY: all test clean
