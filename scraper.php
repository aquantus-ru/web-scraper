<?php

// require 'vendor/autoload.php'; // Not using composer dependencies

function scrape_page($url, $user_agent, $output_format, $output_file, $select_tags) {
    $ch = curl_init();
    curl_setopt($ch, CURLOPT_URL, $url);
    curl_setopt($ch, CURLOPT_RETURNTRANSFER, 1);
    curl_setopt($ch, CURLOPT_USERAGENT, $user_agent);

    // For file:// protocol
    if (strpos($url, 'file://') === 0) {
        $content = file_get_contents($url);
        if ($content === false) {
             fprintf(STDERR, "Error fetching URL: %s\n", $url);
             return;
        }
    } else {
        $content = curl_exec($ch);
        if (curl_errno($ch)) {
            fprintf(STDERR, "Error fetching URL: %s\n", curl_error($ch));
            curl_close($ch);
            return;
        }
        curl_close($ch);
    }

    $dom = new DOMDocument();
    libxml_use_internal_errors(true);
    $dom->loadHTML($content);
    libxml_clear_errors();

    $xpath = new DOMXPath($dom);

    // Extract Metadata
    $title_node = $xpath->query('//title');
    $title = $title_node->length > 0 ? $title_node->item(0)->textContent : "N/A";

    $desc_node = $xpath->query('//meta[@name="description"]/@content');
    $description = $desc_node->length > 0 ? $desc_node->item(0)->nodeValue : "N/A";

    if ($select_tags) {
        // Extract selected tags
        $tags = explode(',', $select_tags);
        $queries = [];
        foreach ($tags as $tag) {
            $queries[] = "//" . trim($tag);
        }
        $query = implode(' | ', $queries);

        $nodes = $xpath->query($query);
        $text_parts = [];
        foreach ($nodes as $node) {
            $text_parts[] = trim($node->textContent);
        }
        $text_content = implode("\n", array_filter($text_parts));

        // Extract links and images (global as per other implementations)
        $links = [];
        $link_nodes = $xpath->query('//a/@href');
        foreach ($link_nodes as $node) {
            $links[] = make_absolute($node->nodeValue, $url);
        }

        $images = [];
        $img_nodes = $xpath->query('//img');
        foreach ($img_nodes as $node) {
            $src = $node->getAttribute('src');
            $alt = $node->getAttribute('alt');
            $images[] = ['src' => make_absolute($src, $url), 'alt' => $alt];
        }

    } else {
        // Clean up DOM
        $unwanted_tags = ["script", "style", "header", "footer", "nav", "noscript", "iframe", "svg", "path"];
        foreach ($unwanted_tags as $tag) {
            $nodes = $xpath->query("//" . $tag);
            // iterator_to_array is needed because DOMNodeList is live
            foreach (iterator_to_array($nodes) as $node) {
                $node->parentNode->removeChild($node);
            }
        }

        // Extract links
        $links = [];
        $link_nodes = $xpath->query('//a/@href');
        foreach ($link_nodes as $node) {
            $links[] = make_absolute($node->nodeValue, $url);
        }

        // Extract images
        $images = [];
        $img_nodes = $xpath->query('//img');
        foreach ($img_nodes as $node) {
            $src = $node->getAttribute('src');
            $alt = $node->getAttribute('alt');
            $images[] = ['src' => make_absolute($src, $url), 'alt' => $alt];
        }

        // Extract Text
        $body = $dom->getElementsByTagName('body')->item(0);
        $text_content = $body ? $body->textContent : "";

        // Clean text
        $lines = explode("\n", $text_content);
        $clean_lines = array_filter(array_map('trim', $lines));
        $text_content = implode("\n", $clean_lines);
    }

    // Generate metadata
    $words = preg_split('/\s+/', $title . " " . $description . " " . substr($text_content, 0, 500));
    $clean_words = [];
    foreach ($words as $w) {
        $w = preg_replace("/[^a-zA-Z0-9]/", "", $w);
        if (strlen($w) > 2) {
            $clean_words[] = strtolower($w);
        }
    }
    $metadata = implode(",", array_slice(array_unique($clean_words), 0, 20));

    $data = [
        'url' => $url,
        'title' => $title,
        'description' => $description,
        'metadata' => $metadata,
        'text' => $text_content,
        'links' => $links,
        'images' => $images
    ];

    save_report($data, $output_format, $output_file);
}

function make_absolute($rel, $base) {
    if (parse_url($rel, PHP_URL_SCHEME) != '') return $rel;
    if ($rel[0] == '#' || $rel[0] == '?') return $base . $rel;

    $parsed_base = parse_url($base);
    $scheme = isset($parsed_base['scheme']) ? $parsed_base['scheme'] : '';
    $host = isset($parsed_base['host']) ? $parsed_base['host'] : '';
    $path = isset($parsed_base['path']) ? $parsed_base['path'] : '/';

    $path = preg_replace('#/[^/]*$#', '', $path);

    if ($rel[0] == '/') $path = '';

    $abs = "$host$path/$rel";
    $re = array('#(/\.?/)#', '#/(?!\.\.)[^/]+/\.\./#');
    for($n=1; $n>0; $abs=preg_replace($re, '/', $abs, -1, $n)) {}

    return $scheme . '://' . $abs;
}

function save_report($data, $output_format, $output_file) {
    if (!$output_file) {
        $output_file = "report." . ($output_format != 'text' ? $output_format : 'txt');
    }

    if ($output_format == 'csv') {
        $fp = fopen($output_file, 'w');
        fputcsv($fp, ['type', 'content']);
        fputcsv($fp, ['url', $data['url']]);
        fputcsv($fp, ['title', $data['title']]);
        fputcsv($fp, ['description', $data['description']]);
        fputcsv($fp, ['metadata', $data['metadata']]);
        fputcsv($fp, ['text', $data['text']]);
        foreach ($data['links'] as $link) {
            fputcsv($fp, ['link', $link]);
        }
        foreach ($data['images'] as $img) {
            fputcsv($fp, ['image', $img['src'] . " | " . $img['alt']]);
        }
        fclose($fp);
    } elseif ($output_format == 'html') {
        $html = "<html><head><title>Scrape Report for {$data['url']}</title></head><body>";
        $html .= "<h1>Scrape Report for <a href='{$data['url']}'>{$data['url']}</a></h1>";
        $html .= "<h2>Title: {$data['title']}</h2>";
        $html .= "<h2>Description: {$data['description']}</h2>";
        $html .= "<h2>Metadata: {$data['metadata']}</h2>";
        $html .= "<h2>Text</h2><p><pre>{$data['text']}</pre></p>";
        $html .= "<h2>Links (" . count($data['links']) . ")</h2><ul>";
        foreach ($data['links'] as $link) {
            $html .= "<li><a href='$link'>$link</a></li>";
        }
        $html .= "</ul>";
        $html .= "<h2>Images (" . count($data['images']) . ")</h2><ul>";
        foreach ($data['images'] as $img) {
            $html .= "<li><a href='{$img['src']}'>{$img['src']}</a><br><img src='{$img['src']}' alt='{$img['alt']}' width='200'></li>";
        }
        $html .= "</ul></body></html>";
        file_put_contents($output_file, $html);
    } else {
        $txt = "URL: {$data['url']}\n";
        $txt .= "Title: {$data['title']}\n";
        $txt .= "Description: {$data['description']}\n\n";
        $txt .= "Metadata: {$data['metadata']}\n\n";
        $txt .= "--- Text ---\n";
        $txt .= "{$data['text']}\n\n";
        $txt .= "--- Links (" . count($data['links']) . ") ---\n";
        foreach ($data['links'] as $link) {
            $txt .= "$link\n";
        }
        $txt .= "\n--- Images (" . count($data['images']) . ") ---\n";
        foreach ($data['images'] as $img) {
            $txt .= "Src: {$img['src']}, Alt: {$img['alt']}\n";
        }
        file_put_contents($output_file, $txt);
    }
}

$url = $argv[1] ?? null;
$user_agent = "Mozilla/5.0 (compatible; my-scraper/1.0)";
$output_format = "text";
$output_file = null;
$select_tags = null;

if ($argc < 2) {
    fprintf(STDERR, "Usage: php scraper.php <URL> [-ua <user_agent>] [-o <output_file>] [-format <text|csv|html>] [-select <tags>]\n");
    exit(1);
}

for ($i = 2; $i < $argc; $i++) {
    if ($argv[$i] == '-ua' && isset($argv[$i + 1])) {
        $user_agent = $argv[++$i];
    } elseif ($argv[$i] == '-o' && isset($argv[$i + 1])) {
        $output_file = $argv[++$i];
    } elseif ($argv[$i] == '-format' && isset($argv[$i + 1])) {
        $output_format = $argv[++$i];
    } elseif ($argv[$i] == '-select' && isset($argv[$i + 1])) {
        $select_tags = $argv[++$i];
    }
}

$ua_map = [
    "chrome" => "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36",
    "firefox" => "Mozilla/5.0 (Windows NT 10.0; Win64; x64; rv:121.0) Gecko/20100101 Firefox/121.0",
    "edge" => "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36 Edg/120.0.0.0"
];

if (array_key_exists(strtolower($user_agent), $ua_map)) {
    $user_agent = $ua_map[strtolower($user_agent)];
}

scrape_page($url, $user_agent, $output_format, $output_file, $select_tags);

?>
