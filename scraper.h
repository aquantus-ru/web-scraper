#ifndef SCRAPER_H
#define SCRAPER_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Struct to hold scraped data
// Struct to hold image data
typedef struct {
    char *src;
    char *alt;
} Image;

// Struct to hold scraped data
typedef struct {
    char *url;
    char *title;
    char *description;
    char *text;
    char **links;
    Image *images;
    char *metadata;
    int num_links;
    int num_images;
} WebPage;

// Function prototypes
WebPage* scrape_page(const char *url, const char *user_agent, const char *select_tags);
void generate_metadata(WebPage *page);
void save_as_text(const WebPage *page, const char *filename);
void save_as_csv(const WebPage *page, const char *filename);
void generate_html_report(const WebPage *page, const char *filename);
void free_web_page(WebPage *page);

#endif // SCRAPER_H
