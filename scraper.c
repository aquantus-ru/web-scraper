#define _DEFAULT_SOURCE
#include <curl/curl.h>
#include "scraper.h"
#include <libxml/HTMLparser.h>
#include <libxml/xpath.h>
#include <libxml/uri.h>
#include <ctype.h>

// Forward declarations
static void parse_html(WebPage *page, const char *html_content, const char *select_tags);
void generate_metadata(WebPage *page);

// Memory struct to hold fetched data
struct MemoryStruct {
  char *memory;
  size_t size;
};

static size_t
WriteMemoryCallback(void *contents, size_t size, size_t nmemb, void *userp)
{
  size_t realsize = size * nmemb;
  struct MemoryStruct *mem = (struct MemoryStruct *)userp;

  char *ptr = realloc(mem->memory, mem->size + realsize + 1);
  if(!ptr) {
    /* out of memory! */
    printf("not enough memory (realloc returned NULL)\n");
    return 0;
  }

  mem->memory = ptr;
  memcpy(&(mem->memory[mem->size]), contents, realsize);
  mem->size += realsize;
  mem->memory[mem->size] = 0;

  return realsize;
}

WebPage* scrape_page(const char *url, const char *user_agent, const char *select_tags) {
    CURL *curl_handle;
    CURLcode res;

    struct MemoryStruct chunk;

    chunk.memory = malloc(1);
    chunk.size = 0;

    curl_global_init(CURL_GLOBAL_ALL);
    curl_handle = curl_easy_init();
    curl_easy_setopt(curl_handle, CURLOPT_URL, url);
    curl_easy_setopt(curl_handle, CURLOPT_USERAGENT, user_agent);
    curl_easy_setopt(curl_handle, CURLOPT_WRITEFUNCTION, WriteMemoryCallback);
    curl_easy_setopt(curl_handle, CURLOPT_WRITEDATA, (void *)&chunk);

    res = curl_easy_perform(curl_handle);

    if(res != CURLE_OK) {
        fprintf(stderr, "curl_easy_perform() failed: %s\n", curl_easy_strerror(res));
        free(chunk.memory);
        curl_easy_cleanup(curl_handle);
        curl_global_cleanup();
        return NULL;
    }

    WebPage *page = malloc(sizeof(WebPage));
    if (!page) {
        perror("Failed to allocate memory for WebPage");
        free(chunk.memory);
        curl_easy_cleanup(curl_handle);
        curl_global_cleanup();
        return NULL;
    }
    page->url = strdup(url);
    if (!page->url) {
        perror("Failed to allocate memory for URL");
        free(page);
        free(chunk.memory);
        curl_easy_cleanup(curl_handle);
        curl_global_cleanup();
        return NULL;
    }
    page->title = NULL;
    page->description = NULL;
    page->text = NULL;
    page->links = NULL;
    page->images = NULL;
    page->metadata = NULL;
    page->num_links = 0;
    page->num_images = 0;

    parse_html(page, chunk.memory, select_tags);
    generate_metadata(page);
    free(chunk.memory);

    curl_easy_cleanup(curl_handle);
    curl_global_cleanup();

    return page;
}

static void parse_html(WebPage *page, const char *html_content, const char *select_tags) {
    htmlDocPtr doc;
    xmlXPathContextPtr context;
    xmlXPathObjectPtr result;
    xmlNodeSetPtr nodeset;
    xmlChar *xpath_title = (xmlChar *)"//title/text()";
    xmlChar *xpath_description = (xmlChar *)"//meta[@name='description']/@content";
    xmlChar *xpath_links = (xmlChar *)"//a/@href";
    xmlChar *xpath_images = (xmlChar *)"//img";
    xmlChar *xpath_text = (xmlChar *)"//body//text()";

    doc = htmlReadMemory(html_content, strlen(html_content), page->url, NULL, HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING);
    if (doc == NULL) {
        fprintf(stderr, "Failed to parse HTML\n");
        return;
    }

    context = xmlXPathNewContext(doc);
    if (context == NULL) {
        fprintf(stderr, "Failed to create XPath context\n");
        xmlFreeDoc(doc);
        return;
    }

    if (select_tags != NULL && strlen(select_tags) > 0) {
        // Build XPath query for selected tags
        // Example: //header | //p
        char *xpath_query = malloc(strlen(select_tags) * 10 + 100); // Rough estimate
        xpath_query[0] = '\0';

        char *tags_copy = strdup(select_tags);
        char *token = strtok(tags_copy, ",");
        while (token) {
            // Trim whitespace (simple approach)
            while(isspace(*token)) token++;
            char *end = token + strlen(token) - 1;
            while(end > token && isspace(*end)) end--;
            *(end+1) = 0;

            if (strlen(xpath_query) > 0) {
                strcat(xpath_query, " | ");
            }
            strcat(xpath_query, "//");
            strcat(xpath_query, token);
            token = strtok(NULL, ",");
        }
        free(tags_copy);

        xpath_text = (xmlChar *)xpath_query;
    } else {
        // Clean up HTML content by removing unwanted tags
        // This is a bit of a hack because libxml2's HTML parser is lenient, but we want to manipulate the DOM before extracting text.
        // Remove unwanted nodes
        const char *unwanted_xpaths[] = {
            "//script", "//style", "//header", "//footer", "//nav", "//noscript", "//iframe", "//svg", "//path"
        };

        for (int i = 0; i < sizeof(unwanted_xpaths) / sizeof(unwanted_xpaths[0]); ++i) {
            xmlXPathObjectPtr unwanted = xmlXPathEvalExpression((xmlChar *)unwanted_xpaths[i], context);
            if (unwanted && !xmlXPathNodeSetIsEmpty(unwanted->nodesetval)) {
                for (int j = 0; j < unwanted->nodesetval->nodeNr; ++j) {
                    xmlUnlinkNode(unwanted->nodesetval->nodeTab[j]);
                    xmlFreeNode(unwanted->nodesetval->nodeTab[j]);
                }
            }
            if (unwanted) xmlXPathFreeObject(unwanted);
        }
    }

    // Extract title
    result = xmlXPathEvalExpression(xpath_title, context);
    if (!xmlXPathNodeSetIsEmpty(result->nodesetval)) {
        nodeset = result->nodesetval;
        if (nodeset->nodeTab[0]->content) {
            page->title = strdup((const char *)nodeset->nodeTab[0]->content);
        }
    }
    xmlXPathFreeObject(result);

    // Extract description
    result = xmlXPathEvalExpression(xpath_description, context);
    if (!xmlXPathNodeSetIsEmpty(result->nodesetval)) {
        nodeset = result->nodesetval;
        if (nodeset->nodeTab[0]->children && nodeset->nodeTab[0]->children->content) {
            page->description = strdup((const char *)nodeset->nodeTab[0]->children->content);
        }
    }
    xmlXPathFreeObject(result);

    // Extract links
    result = xmlXPathEvalExpression(xpath_links, context);
    if (xmlXPathNodeSetIsEmpty(result->nodesetval)) {
        xmlXPathFreeObject(result);
    } else {
        nodeset = result->nodesetval;
        page->num_links = nodeset->nodeNr;
        page->links = malloc(page->num_links * sizeof(char *));
        if (!page->links) {
            perror("Failed to allocate memory for links");
            xmlXPathFreeObject(result);
            xmlXPathFreeContext(context);
            xmlFreeDoc(doc);
            return;
        }
        for (int i = 0; i < page->num_links; ++i) {
            const xmlNode *node = nodeset->nodeTab[i];
            if (node->children && node->children->content) {
                xmlChar *href = xmlNodeGetContent(node);
                xmlChar *absolute_url = xmlBuildURI(href, (const xmlChar *)page->url);
                page->links[i] = strdup((const char *)absolute_url);
                if (!page->links[i]) {
                    perror("Failed to allocate memory for link");
                    // In a real-world scenario, you'd want to handle this more gracefully
                }
                xmlFree(absolute_url);
                xmlFree(href);
            }
        }
        xmlXPathFreeObject(result);
    }

    // Extract images
    result = xmlXPathEvalExpression(xpath_images, context);
     if (xmlXPathNodeSetIsEmpty(result->nodesetval)) {
        xmlXPathFreeObject(result);
    } else {
        nodeset = result->nodesetval;
        page->num_images = nodeset->nodeNr;
        page->images = malloc(page->num_images * sizeof(Image));
        if (!page->images) {
            perror("Failed to allocate memory for images");
            xmlXPathFreeObject(result);
            xmlXPathFreeContext(context);
            xmlFreeDoc(doc);
            return;
        }
        for (int i = 0; i < page->num_images; ++i) {
            xmlNodePtr node = nodeset->nodeTab[i];
            xmlChar *src = xmlGetProp(node, (const xmlChar *)"src");
            xmlChar *alt = xmlGetProp(node, (const xmlChar *)"alt");

            if (src) {
                xmlChar *absolute_url = xmlBuildURI(src, (const xmlChar *)page->url);
                page->images[i].src = strdup((const char *)absolute_url);
                xmlFree(absolute_url);
            } else {
                page->images[i].src = NULL;
            }

            if (alt) {
                page->images[i].alt = strdup((const char *)alt);
            } else {
                page->images[i].alt = NULL;
            }

            xmlFree(src);
            xmlFree(alt);
        }
        xmlXPathFreeObject(result);
    }

    // Extract text
    result = xmlXPathEvalExpression(xpath_text, context);
    if (result && !xmlXPathNodeSetIsEmpty(result->nodesetval)) {
        nodeset = result->nodesetval;

        // Calculate required size
        size_t total_size = 0;
        for (int i = 0; i < nodeset->nodeNr; i++) {
            xmlNodePtr node = nodeset->nodeTab[i];
            xmlChar *content = xmlNodeGetContent(node);
            if (content) {
                total_size += xmlStrlen(content) + 1; // +1 for newline
                xmlFree(content);
            }
        }

        page->text = malloc(total_size + 1);
        if (page->text) {
            page->text[0] = '\0';
            for (int i = 0; i < nodeset->nodeNr; i++) {
                xmlNodePtr node = nodeset->nodeTab[i];
                xmlChar *content = xmlNodeGetContent(node);
                if (content) {
                    // Check if content is not just whitespace
                    int has_content = 0;
                    for (int k = 0; k < xmlStrlen(content); k++) {
                        if (!isspace(content[k])) {
                            has_content = 1;
                            break;
                        }
                    }

                    if (has_content) {
                        strcat(page->text, (const char *)content);
                        strcat(page->text, "\n");
                    }
                    xmlFree(content);
                }
            }
        }
    } else {
        // If result is empty or NULL, ensure page->text is not NULL
        page->text = strdup("");
    }
    if (result) xmlXPathFreeObject(result);

    if (select_tags != NULL && strlen(select_tags) > 0) {
        free(xpath_text);
    }

    xmlXPathFreeContext(context);
    xmlFreeDoc(doc);
}

// A simple hash function for strings
unsigned long hash(const char *str) {
    unsigned long hash = 5381;
    int c;
    while ((c = *str++))
        hash = ((hash << 5) + hash) + c; /* hash * 33 + c */
    return hash;
}


// A simple set implementation to store unique words
typedef struct {
    char **words;
    int size;
    int capacity;
    unsigned long *hashes;
} WordSet;

WordSet* create_word_set(int capacity) {
    WordSet *set = malloc(sizeof(WordSet));
    set->words = malloc(capacity * sizeof(char *));
    set->hashes = malloc(capacity * sizeof(unsigned long));
    set->size = 0;
    set->capacity = capacity;
    return set;
}

void add_to_word_set(WordSet *set, const char *word) {
    if (set->size >= set->capacity) {
        // Simple resizing, could be improved
        set->capacity *= 2;
        set->words = realloc(set->words, set->capacity * sizeof(char *));
        set->hashes = realloc(set->hashes, set->capacity * sizeof(unsigned long));
    }

    unsigned long h = hash(word);
    for (int i = 0; i < set->size; ++i) {
        if (set->hashes[i] == h && strcmp(set->words[i], word) == 0) {
            return; // Word already in set
        }
    }

    set->words[set->size] = strdup(word);
    set->hashes[set->size] = h;
    set->size++;
}

void free_word_set(WordSet *set) {
    for (int i = 0; i < set->size; ++i) {
        free(set->words[i]);
    }
    free(set->words);
    free(set->hashes);
    free(set);
}

void tokenize_and_add_to_set(WordSet *set, const char *text) {
    if (!text) return;

    char *copy = strdup(text);
    char *p = copy;
    while (*p) {
        if (!isalnum(*p)) {
            *p = ' ';
        } else {
            *p = tolower(*p);
        }
        p++;
    }


    char *token = strtok(copy, " ");
    while (token) {
        if (strlen(token) > 2) { // Simple stop word filter
            add_to_word_set(set, token);
        }
        token = strtok(NULL, " ");
    }
    free(copy);
}


void generate_metadata(WebPage *page) {
    WordSet *set = create_word_set(100);

    tokenize_and_add_to_set(set, page->url);
    tokenize_and_add_to_set(set, page->title);
    tokenize_and_add_to_set(set, page->description);

    for (int i = 0; i < page->num_links; ++i) {
        tokenize_and_add_to_set(set, page->links[i]);
    }

    for (int i = 0; i < page->num_images; ++i) {
        tokenize_and_add_to_set(set, page->images[i].alt);
    }

    size_t total_len = 0;
    for (int i = 0; i < set->size; ++i) {
        total_len += strlen(set->words[i]) + 1; // +1 for comma
    }

    page->metadata = malloc(total_len);
    page->metadata[0] = '\0';

    for (int i = 0; i < set->size; ++i) {
        strcat(page->metadata, set->words[i]);
        if (i < set->size - 1) {
            strcat(page->metadata, ",");
        }
    }

    free_word_set(set);
}


void save_as_text(const WebPage *page, const char *filename) {
    FILE *fp = fopen(filename, "w");
    if (fp == NULL) {
        perror("Failed to open file");
        return;
    }

    fprintf(fp, "URL: %s\n", page->url);
    fprintf(fp, "Title: %s\n", page->title ? page->title : "N/A");
    fprintf(fp, "Description: %s\n\n", page->description ? page->description : "N/A");
    fprintf(fp, "Metadata: %s\n\n", page->metadata ? page->metadata : "N/A");

    fprintf(fp, "--- Text ---\n%s\n\n", page->text ? page->text : "N/A");

    fprintf(fp, "--- Links (%d) ---\n", page->num_links);
    for (int i = 0; i < page->num_links; ++i) {
        fprintf(fp, "%s\n", page->links[i]);
    }

    fprintf(fp, "\n--- Images (%d) ---\n", page->num_images);
    for (int i = 0; i < page->num_images; ++i) {
        fprintf(fp, "Src: %s, Alt: %s\n", page->images[i].src ? page->images[i].src : "N/A", page->images[i].alt ? page->images[i].alt : "N/A");
    }

    fclose(fp);
}

void save_as_csv(const WebPage *page, const char *filename) {
    FILE *fp = fopen(filename, "w");
    if (fp == NULL) {
        perror("Failed to open file");
        return;
    }

    fprintf(fp, "type,content\n");
    fprintf(fp, "url,%s\n", page->url);
    fprintf(fp, "title,%s\n", page->title ? page->title : "");
    fprintf(fp, "description,%s\n", page->description ? page->description : "");
    fprintf(fp, "metadata,%s\n", page->metadata ? page->metadata : "");
    fprintf(fp, "text,\"%s\"\n", page->text ? page->text : "");
    for (int i = 0; i < page->num_links; ++i) {
        fprintf(fp, "link,%s\n", page->links[i]);
    }
    for (int i = 0; i < page->num_images; ++i) {
        fprintf(fp, "image,%s,\"%s\"\n", page->images[i].src ? page->images[i].src : "", page->images[i].alt ? page->images[i].alt : "");
    }

    fclose(fp);
}

void generate_html_report(const WebPage *page, const char *filename) {
    FILE *fp = fopen(filename, "w");
    if (fp == NULL) {
        perror("Failed to open file");
        return;
    }

    fprintf(fp, "<html>\n<head>\n<title>Scrape Report for %s</title>\n</head>\n<body>\n", page->url);
    fprintf(fp, "<h1>Scrape Report for <a href=\"%s\">%s</a></h1>\n", page->url, page->url);
    fprintf(fp, "<h2>Title: %s</h2>\n", page->title ? page->title : "N/A");
    fprintf(fp, "<h2>Description: %s</h2>\n", page->description ? page->description : "N/A");
    fprintf(fp, "<h2>Metadata: %s</h2>\n", page->metadata ? page->metadata : "N/A");

    fprintf(fp, "<h2>Text</h2>\n<p>%s</p>\n", page->text ? page->text : "N/A");

    fprintf(fp, "<h2>Links (%d)</h2>\n<ul>\n", page->num_links);
    for (int i = 0; i < page->num_links; ++i) {
        fprintf(fp, "<li><a href=\"%s\">%s</a></li>\n", page->links[i], page->links[i]);
    }
    fprintf(fp, "</ul>\n");

    fprintf(fp, "<h2>Images (%d)</h2>\n<ul>\n", page->num_images);
    for (int i = 0; i < page->num_images; ++i) {
        fprintf(fp, "<li><a href=\"%s\">%s</a><br><img src=\"%s\" alt=\"%s\" width=\"200\"></li>\n", page->images[i].src ? page->images[i].src : "", page->images[i].src ? page->images[i].src : "", page->images[i].src ? page->images[i].src : "", page->images[i].alt ? page->images[i].alt : "");
    }
    fprintf(fp, "</ul>\n");

    fprintf(fp, "</body>\n</html>\n");

    fclose(fp);
}
void free_web_page(WebPage *page) {
    if (page) {
        free(page->url);
        free(page->title);
        free(page->description);
        free(page->text);
        free(page->metadata);
        if (page->links) {
            for (int i = 0; i < page->num_links; ++i) {
                free(page->links[i]);
            }
            free(page->links);
        }
        if (page->images) {
            for (int i = 0; i < page->num_images; ++i) {
                free(page->images[i].src);
                free(page->images[i].alt);
            }
            free(page->images);
        }
        free(page);
    }
}


int main(int argc, char *argv[]) {
    const char *url = NULL;
    const char *user_agent = "Mozilla/5.0 (compatible; my-scraper/1.0)";
    const char *output_format = "text";
    const char *output_file = NULL;
    const char *select_tags = NULL;

    if (argc < 2) {
        fprintf(stderr, "Usage: %s <URL> [-ua <user_agent>] [-o <output_file>] [-format <text|csv|html>] [-select <tags>]\n", argv[0]);
        return 1;
    }

    url = argv[1];

    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "-ua") == 0 && i + 1 < argc) {
            user_agent = argv[++i];
        } else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            output_file = argv[++i];
        } else if (strcmp(argv[i], "-format") == 0 && i + 1 < argc) {
            output_format = argv[++i];
        } else if (strcmp(argv[i], "-select") == 0 && i + 1 < argc) {
            select_tags = argv[++i];
        }
    }

    if (strcmp(user_agent, "chrome") == 0) {
        user_agent = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36";
    } else if (strcmp(user_agent, "firefox") == 0) {
        user_agent = "Mozilla/5.0 (Windows NT 10.0; Win64; x64; rv:121.0) Gecko/20100101 Firefox/121.0";
    } else if (strcmp(user_agent, "edge") == 0) {
        user_agent = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36 Edg/120.0.0.0";
    }

    WebPage *page = scrape_page(url, user_agent, select_tags);

    if (page) {
        char default_filename[100];
        if (output_file == NULL) {
            if (strcmp(output_format, "csv") == 0) {
                snprintf(default_filename, sizeof(default_filename), "report.csv");
            } else if (strcmp(output_format, "html") == 0) {
                snprintf(default_filename, sizeof(default_filename), "report.html");
            } else {
                snprintf(default_filename, sizeof(default_filename), "report.txt");
            }
            output_file = default_filename;
        }

        if (strcmp(output_format, "csv") == 0) {
            save_as_csv(page, output_file);
        } else if (strcmp(output_format, "html") == 0) {
            generate_html_report(page, output_file);
        } else {
            save_as_text(page, output_file);
        }
        free_web_page(page);
    }

    return 0;
}
