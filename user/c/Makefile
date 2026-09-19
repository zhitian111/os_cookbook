BUILD_DIR ?= build
USER_C_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
OUTPUT := $(abspath $(BUILD_DIR))
.PHONY: all build clean shell cat
all: build
build: shell cat
shell cat:
	$(MAKE) -C $(USER_C_ROOT)/apps/$@ all BUILD_DIR=$(OUTPUT)/$@
clean:
	rm -rf -- $(BUILD_DIR)
