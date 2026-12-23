# make -j            build and run all tests
# make -j san        the same with AddressSanitizer and UBSan
# make -j cxx        the same, compiled as C++
# make -j examples   build and run the examples
# make docs          copy the code from the headers into docs/*.md
# make docs-check    fail if docs are out of date, run the code in the docs
CC       ?= cc
CXX      ?= c++
PYTHON   ?= python3
B        ?= build
WARN     := -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wcast-qual -Wundef -Werror
CFLAGS   ?= -O2
CPPFLAGS := -Iinclude/bbm

HEADERS  := $(wildcard include/bbm/*.h) tests/check.h
TESTS    := $(patsubst tests/%.c,%,$(wildcard tests/test_*.c))
EXAMPLES := $(patsubst examples/%.c,%,$(wildcard examples/*.c))

.SECONDARY:
.PHONY: test san cxx examples docs docs-check clean
test: $(TESTS:%=$(B)/%.ok)
san: $(TESTS:%=$(B)/san/%.ok)
cxx: $(TESTS:%=$(B)/cxx/%.ok)
examples: $(EXAMPLES:%=$(B)/%.ok)

$(B)/%.ok: $(B)/%
	@$< > $@.log && cat $@.log && touch $@ || { cat $@.log; exit 1; }

$(B)/%: tests/%.c $(HEADERS)
	@mkdir -p $(@D)
	$(CC) -std=c99 $(CFLAGS) $(WARN) $(CPPFLAGS) $< -o $@
$(B)/san/%: tests/%.c $(HEADERS)
	@mkdir -p $(@D)
	$(CC) -std=c99 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all $(WARN) $(CPPFLAGS) $< -o $@
$(B)/cxx/%: tests/%.c $(HEADERS)
	@mkdir -p $(@D)
	$(CXX) -x c++ -std=c++11 $(CFLAGS) $(WARN) $(CPPFLAGS) $< -o $@
$(B)/%: examples/%.c $(HEADERS)
	@mkdir -p $(@D)
	$(CC) -std=c99 $(CFLAGS) $(WARN) $(CPPFLAGS) $< -o $@

docs:
	$(PYTHON) tools/docs.py sync
docs-check:
	$(PYTHON) tools/docs.py check
clean:
	rm -rf $(B)
