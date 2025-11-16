# Markdown Parsing Tests

This directory contains tests for the markdown code block parsing feature.

## Test Files

### Test 1: Basic Markdown with Multiple Hardv Blocks
- **1.in**: Markdown file with various `hardv` code blocks and non-hardv content
- Tests:
  - Python code blocks are not touched
  - `{hardv}`, `{hardv, options}`, and `hardv` syntax all work
  - Inline code blocks (indented with "test") are not parsed
  - Multiple cards in one block separated by `%%`
  - Prose and headers remain untouched

### Test 2: Vanilla Format (Backward Compatibility)
- **2.in**: Traditional .fc format without markdown
- Tests:
  - Standard hardv format still works
  - Comments with `%%` are preserved
  - No markdown syntax involved

### Test 3: Mixed Content
- **3.in**: Rich markdown with various elements
- Tests:
  - Markdown headers, lists, and paragraphs preserved
  - Multiple non-hardv code blocks (python) are untouched
  - Multiple hardv blocks with different syntax variations
  - Code blocks with language-specific attributes

### Test 4: Edge Cases
- **4.in**: Various edge cases
- Tests:
  - Inline code mentioning `hardv` is not parsed
  - JavaScript code blocks are not touched
  - Pre-existing NEXT/PREV fields are updated correctly
  - Indented code blocks are not parsed
  - Cards without prior schedules get initial schedules

### Test 5: Custom MOD in Markdown
- **5.in**: Cards with embedded MOD fields
- Tests:
  - Multi-line MOD field (embedded shell script) works in markdown
  - MOD fields are preserved in output
  - Multiple blocks with different MOD configurations

## Expected Behavior

When parsing markdown files:
1. Only fenced code blocks starting at column 0 with language `hardv` or `{hardv}` or `{hardv, ...}` are parsed
2. Content outside hardv blocks remains completely unchanged
3. Within hardv blocks, the standard hardv format applies
4. NEXT/PREV fields are added/updated within the code blocks
5. The opening and closing fence markers (``` lines) are preserved
6. All markdown formatting, headers, lists, paragraphs, etc. are preserved

## Running Tests

```bash
cd test/markdown
./run
```

Tests use the same infrastructure as other hardv tests:
- **.in**: Input file (markdown or vanilla format)
- **.ans**: Expected output after running hardv
- **.act**: Simulated user actions (responses to quiz prompts)
- **.arg**: Command-line arguments to hardv (usually empty)
- **.now**: Simulated current time as Unix timestamp (997515066 = 2001-08-21 15:31:06 +0800)
