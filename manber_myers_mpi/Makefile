# Simple Makefile for MPI Manber–Myers (h-doubling)
# Requires: mpicxx (OpenMPI or MPICH)

CXX      ?= mpicxx
CXXFLAGS ?= -O3 -std=c++17 -march=native -DNDEBUG
LDFLAGS  ?=

BUILD    := build
SRC_DIR  := src
BIN_DIR  := $(BUILD)

TARGETS  := $(BIN_DIR)/mm_mpi $(BIN_DIR)/gen_data

all: $(TARGETS)

$(BIN_DIR):
	@mkdir -p $(BIN_DIR)

$(BIN_DIR)/mm_mpi: $(SRC_DIR)/mm_mpi.cpp | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $< -o $@ $(LDFLAGS)

$(BIN_DIR)/gen_data: $(SRC_DIR)/gen_data.cpp | $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $< -o $@ $(LDFLAGS)

clean:
	rm -rf $(BUILD)

.PHONY: all clean