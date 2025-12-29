import argparse
import requests
from requests_file import FileAdapter
from lxml import html
from lxml.html import tostring
from urllib.parse import urljoin, urlparse
import sys
import collections
import string
import csv

def scrape_page(url, user_agent, output_format, output_file):
    headers = {'User-Agent': user_agent}
    s = requests.Session()
    s.mount('file://', FileAdapter())

    try:
        response = s.get(url, headers=headers)
        response.raise_for_status()
    except requests.RequestException as e:
        print(f"Error fetching URL: {e}", file=sys.stderr)
        return

    tree = html.fromstring(response.content)

    # Make links absolute
    tree.make_links_absolute(url)

    # Extract metadata
    title = tree.xpath('//title/text()')
    title = title[0] if title else "N/A"

    description = tree.xpath('//meta[@name="description"]/@content')
    description = description[0] if description else "N/A"

    # Extract images (before cleaning, maybe? No, cleaning shouldn't remove article images if we exclude footer/header)
    # The C version extracts images from the whole page.
    # But we want to exclude images in footer/header? The C version implementation extracted ALL images.
    # The prompt says "exclude text in footer header links images".
    # Let's clean the tree first.

    unwanted_tags = ["script", "style", "header", "footer", "nav", "noscript", "iframe", "svg", "path"]
    # Also clean unwanted elements to produce clean text
    # But wait, if we remove them from the tree, we can't extract them later?
    # The C version cleans BEFORE extracting links/images?
    # Let's check my C change.
    # In C, I remove unwanted nodes, THEN extract links, images and text.
    # So if an image is in the footer, it is GONE.
    # This aligns with "only saves content in article or text from the page".

    # Clean tree
    for tag in unwanted_tags:
        for element in tree.xpath(f'//{tag}'):
            element.drop_tree()

    # Extract links
    links = tree.xpath('//a/@href')

    # Extract images
    images = []
    for img in tree.xpath('//img'):
        src = img.get('src')
        alt = img.get('alt')
        images.append({'src': src, 'alt': alt})

    # Extract text
    # Use body text content to avoid title/head metadata
    body = tree.xpath('//body')
    if body:
        text_content = body[0].text_content()
    else:
        text_content = tree.text_content()

    # Basic whitespace cleanup
    text_content = "\n".join([line.strip() for line in text_content.splitlines() if line.strip()])

    # Generate metadata (keywords)
    words = []
    if title != "N/A": words.extend(title.split())
    if description != "N/A": words.extend(description.split())
    # Add some from text
    words.extend(text_content.split()[:50]) # First 50 words

    # Simple filtering
    clean_words = []
    for w in words:
        w = ''.join(e for e in w if e.isalnum())
        if len(w) > 2:
            clean_words.append(w.lower())

    metadata = ",".join(list(set(clean_words)))

    data = {
        'url': url,
        'title': title,
        'description': description,
        'metadata': metadata,
        'text': text_content,
        'links': links,
        'images': images
    }

    save_report(data, output_format, output_file)

def save_report(data, output_format, output_file):
    if not output_file:
        output_file = f"report.{output_format if output_format != 'text' else 'txt'}"

    if output_format == 'csv':
        with open(output_file, 'w', newline='', encoding='utf-8') as f:
            writer = csv.writer(f)
            writer.writerow(['type', 'content'])
            writer.writerow(['url', data['url']])
            writer.writerow(['title', data['title']])
            writer.writerow(['description', data['description']])
            writer.writerow(['metadata', data['metadata']])
            writer.writerow(['text', data['text']])
            for link in data['links']:
                writer.writerow(['link', link])
            for img in data['images']:
                writer.writerow(['image', f"{img['src']} | {img['alt']}"])
    elif output_format == 'html':
        with open(output_file, 'w', encoding='utf-8') as f:
            f.write(f"<html><head><title>Scrape Report for {data['url']}</title></head><body>")
            f.write(f"<h1>Scrape Report for <a href='{data['url']}'>{data['url']}</a></h1>")
            f.write(f"<h2>Title: {data['title']}</h2>")
            f.write(f"<h2>Description: {data['description']}</h2>")
            f.write(f"<h2>Metadata: {data['metadata']}</h2>")
            f.write(f"<h2>Text</h2><p><pre>{data['text']}</pre></p>")
            f.write(f"<h2>Links ({len(data['links'])})</h2><ul>")
            for link in data['links']:
                f.write(f"<li><a href='{link}'>{link}</a></li>")
            f.write("</ul>")
            f.write(f"<h2>Images ({len(data['images'])})</h2><ul>")
            for img in data['images']:
                src = img['src'] or ""
                alt = img['alt'] or "N/A"
                f.write(f"<li><a href='{src}'>{src}</a><br><img src='{src}' alt='{alt}' width='200'></li>")
            f.write("</ul></body></html>")
    else:
        with open(output_file, 'w', encoding='utf-8') as f:
            f.write(f"URL: {data['url']}\n")
            f.write(f"Title: {data['title']}\n")
            f.write(f"Description: {data['description']}\n\n")
            f.write(f"Metadata: {data['metadata']}\n\n")
            f.write("--- Text ---\n")
            f.write(f"{data['text']}\n\n")
            f.write(f"--- Links ({len(data['links'])}) ---\n")
            for link in data['links']:
                f.write(f"{link}\n")
            f.write(f"\n--- Images ({len(data['images'])}) ---\n")
            for img in data['images']:
                src = img['src'] or "N/A"
                alt = img['alt'] or "N/A"
                f.write(f"Src: {src}, Alt: {alt}\n")

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Web Scraper")
    parser.add_argument("url", help="The URL to scrape")
    parser.add_argument("-ua", "--user-agent", default="Mozilla/5.0 (compatible; my-scraper/1.0)", help="User Agent string or alias (chrome, firefox, edge)")
    parser.add_argument("-o", "--output", help="Output file")
    parser.add_argument("-format", "--format", choices=['text', 'csv', 'html'], default='text', help="Output format")

    args = parser.parse_args()

    ua_map = {
        "chrome": "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36",
        "firefox": "Mozilla/5.0 (Windows NT 10.0; Win64; x64; rv:121.0) Gecko/20100101 Firefox/121.0",
        "edge": "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36 Edg/120.0.0.0"
    }

    user_agent = ua_map.get(args.user_agent.lower(), args.user_agent)

    scrape_page(args.url, user_agent, args.format, args.output)
