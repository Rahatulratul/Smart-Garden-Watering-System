# Smart Garden Watering System
#
#   make          build the program (./garden)
#   make run      build and run it
#   make debug    build ./garden_debug with ThreadSanitizer (finds data races)
#   make clean    delete the programs and the output folder
#
# Note: the command lines below must start with a TAB, not spaces.

CC      = gcc
CFLAGS  = -Wall -Wextra -std=gnu11 -O2 -pthread -Iinclude
SRC     = $(wildcard src/*.c)
HEADERS = $(wildcard include/*.h)

garden: $(SRC) $(HEADERS)
	$(CC) $(CFLAGS) $(SRC) -o garden -lm

run: garden
	./garden

debug: $(SRC) $(HEADERS)
	$(CC) -Wall -Wextra -std=gnu11 -g -O1 -pthread -fsanitize=thread -Iinclude $(SRC) -o garden_debug -lm

clean:
	rm -rf garden garden_debug output

.PHONY: run debug clean
