CC ?= gcc
CFLAGS ?= -std=c11 -Wall -Wextra -Werror -O2
WING_CFLAGS := $(shell pkg-config --cflags WINGs 2>/dev/null)
WING_LIBS   := $(shell pkg-config --libs WINGs 2>/dev/null)

TARGET := wmdconfigurator
SRCS   := src/main.c src/xrandr_parser.c src/xrandr_apply.c src/layout_canvas.c
OBJS   := $(SRCS:.c=.o)

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(WING_LIBS) -lX11

src/%.o: src/%.c
	$(CC) $(CFLAGS) $(WING_CFLAGS) -c -o $@ $<

clean:
	rm -f $(OBJS) $(TARGET)

.PHONY: all clean