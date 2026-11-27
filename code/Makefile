# Makefile — ocsh mini-shell
#   make          build ./ocsh
#   make run      build and start the shell
#   make test     run the automatic tests
#   make clean    remove compiled files

CC      = gcc
CFLAGS  = -Wall -Wextra -std=c11 -D_GNU_SOURCE -g
SRC     = $(wildcard src/*.c)
OBJ     = $(SRC:.c=.o)

# Use GNU readline (arrow keys, Tab completion) if it is installed:
#   sudo apt install libreadline-dev
ifneq ($(wildcard /usr/include/readline/readline.h),)
  CFLAGS += -DUSE_READLINE
  LDLIBS += -lreadline
endif

ocsh: $(OBJ)
	$(CC) $(CFLAGS) -o $@ $(OBJ) $(LDLIBS)

src/%.o: src/%.c src/ocsh.h
	$(CC) $(CFLAGS) -c -o $@ $<

run: ocsh
	./ocsh

test: ocsh
	./tests/run_tests.sh

clean:
	rm -f src/*.o ocsh

.PHONY: run test clean
