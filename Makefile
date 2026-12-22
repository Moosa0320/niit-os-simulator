CXX = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -pthread
RAYLIB_FLAGS ?= $(shell pkg-config --cflags --libs raylib 2>/dev/null)

.PHONY: all graphics
all: niit-os

niit-os: main.cpp
	$(CXX) $(CXXFLAGS) main.cpp -o $@

graphics: niit-os-gui

niit-os-gui: main.cpp
	@test -n "$(RAYLIB_FLAGS)" || { echo 'Install Raylib and pkg-config, or set RAYLIB_FLAGS.'; exit 1; }
	$(CXX) $(CXXFLAGS) -DUSE_RAYLIB main.cpp -o $@ $(RAYLIB_FLAGS)
