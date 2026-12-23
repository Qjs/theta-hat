ZIG ?= python3 -m ziglang
FLAGS = -std=c99 -O2 -Wall -Wextra -Werror -Isrc
.PHONY: all check serve
all: web/fit.wasm
web/fit.wasm: src/app.c src/fit.c src/fit.h Makefile
	$(ZIG) cc -target wasm32-wasi -mexec-model=reactor $(FLAGS) -Wl,--export=input_ptr -Wl,--export=run -Wl,--strip-all src/app.c src/fit.c -o $@
build/test: tests/test.c src/fit.c src/fit.h
	mkdir -p build
	$(CC) $(FLAGS) tests/test.c src/fit.c -lm -o $@
check: build/test web/fit.wasm
	./build/test
	node tests/smoke.mjs
serve: all
	python3 -m http.server 8080 --bind 127.0.0.1 --directory web
