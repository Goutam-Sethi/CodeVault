CC = gcc
CFLAGS = -Wall -Wextra -std=c11

TARGET = codevault
SRC = src/main.c src/init.c src/status.c src/hash.c src/add.c src/object.c src/commit.c src/restore.c src/diff.c src/ignore.c

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) $(SRC) -Iinclude -o $(TARGET)

clean:
	rm -f $(TARGET)

test: $(TARGET)
	./tests/test_codevault.sh
