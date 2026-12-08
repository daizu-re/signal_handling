CC = gcc
CFLAGS = -Wall -Wextra -std=c11 -O2 -g
SRC = src/signal_engine.c src/main.c
TARGET = signal_engine

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) -o $(TARGET) $(SRC)

run: $(TARGET)
	./$(TARGET)

demo: $(TARGET)
	./$(TARGET) -d

clean:
	rm -f $(TARGET) $(TARGET).exe
