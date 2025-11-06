#!/bin/bash

# Build the scraper
make

# Test case 1: Scrape a simple page and save as text
./scraper https://example.com -o report.txt -format text
if [ -f report.txt ] && grep -q "Metadata:" report.txt; then
    echo "Test Case 1 Passed: report.txt created and contains metadata"
else
    echo "Test Case 1 Failed: report.txt not created or does not contain metadata"
fi

# Test case 2: Scrape and save as CSV
./scraper https://example.com -o report.csv -format csv
if [ -f report.csv ]; then
    echo "Test Case 2 Passed: report.csv created"
else
    echo "Test Case 2 Failed: report.csv not created"
fi

# Test case 3: Scrape and save as HTML
./scraper https://example.com -o report.html -format html
if [ -f report.html ]; then
    echo "Test Case 3 Passed: report.html created"
else
    echo "Test Case 3 Failed: report.html not created"
fi

# Clean up
make clean
rm -f report.txt report.csv report.html
