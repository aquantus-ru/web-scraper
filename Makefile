CC=gcc
CFLAGS= -Wall -g -std=c99 `xml2-config --cflags`
LDFLAGS=`curl-config --libs` `xml2-config --libs`
SOURCES=scraper.c
OBJECTS=$(SOURCES:.c=.o)
EXECUTABLE=scraper

all: $(EXECUTABLE)

$(EXECUTABLE): $(OBJECTS)
	$(CC) $(OBJECTS) -o $@ $(LDFLAGS)

static: $(OBJECTS)
	$(CC) $(OBJECTS) -o $(EXECUTABLE) -static $(LDFLAGS) `curl-config --static-libs` `xml2-config --libs` -ldl -lpthread -lz -lssl -lcrypto

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJECTS) $(EXECUTABLE)
