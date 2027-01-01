CFLAGS ?= -O2 -g -Wall -Wextra
FLAGS = -std=c11 $(CFLAGS)
OUT = build
EXAMPLES = ecs_platformer pool_table no_simulation

all: $(EXAMPLES:%=$(OUT)/%) $(OUT)/test $(OUT)/numbers_float $(OUT)/numbers_double

$(OUT)/%: examples/%.c unboxed2d.c unboxed2d.h box2d_math.inl | $(OUT)
	$(CC) $(FLAGS) $< unboxed2d.c -lm -o $@

$(OUT)/test: tests/test.c unboxed2d.c unboxed2d.h box2d_math.inl | $(OUT)
	$(CC) $(FLAGS) $< unboxed2d.c -lm -o $@

$(OUT)/numbers_float: tests/numbers.c unboxed2d.c unboxed2d.h box2d_math.inl | $(OUT)
	$(CC) $(FLAGS) $< unboxed2d.c -lm -o $@

$(OUT)/numbers_double: tests/numbers.c unboxed2d.c unboxed2d.h box2d_math.inl | $(OUT)
	$(CC) $(FLAGS) -DUB_DOUBLE $< unboxed2d.c -lm -o $@

$(OUT):
	mkdir -p $(OUT)

test: all
	$(OUT)/test
	$(OUT)/numbers_float > $(OUT)/float.txt || { cat $(OUT)/float.txt; exit 1; }
	$(OUT)/numbers_double > $(OUT)/double.txt || { cat $(OUT)/double.txt; exit 1; }
	cmp $(OUT)/float.txt $(OUT)/double.txt
	CC="$(CC)" CXX="$(CXX)" tests/macros.sh
	for e in $(EXAMPLES); do echo "== $$e"; $(OUT)/$$e || exit 1; done

# The one-file version, for copying into a project.
single:
	python3 tools/single_header.py
	CC="$(CC)" CXX="$(CXX)" tests/single_header.sh

# Needs a checkout of Box2D and a build of it.
versus: | $(OUT)
	$(CC) -std=gnu11 -O2 -DNDEBUG -I$(BOX2D)/include bench/versus_box2d.c unboxed2d.c $(BOX2D_LIB) -lm -lpthread -o $(OUT)/versus
	$(OUT)/versus

clean:
	rm -rf $(OUT)

# The browser demo. Needs clang and wasm-ld.
demo: | $(OUT)
	clang --target=wasm32 -std=c11 -O2 -ffreestanding -fbuiltin -mbulk-memory -fvisibility=hidden -nostdlib -Idemo/wasm \
		-Wl,--no-entry -Wl,--export-dynamic -Wl,--allow-undefined -Wl,-z,stack-size=262144 \
		demo/demo.c unboxed2d.c demo/wasm/string.c -o $(OUT)/demo.wasm
	python3 demo/build.py $(OUT)/demo.wasm demo/page.html $(OUT)/demo.html

.PHONY: all test single versus demo clean
