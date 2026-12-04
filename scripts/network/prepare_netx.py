"""Apply measured ThreadX IP priority/stack budgets without vendor edits."""

import sys
from pathlib import Path

source, output = map(Path, sys.argv[1:])
text = source.read_text()
needle = '#define IP_THREAD_PRIORITY                  (2)'
if text.count(needle) != 1:
    raise SystemExit('Infineon IP priority changed; review adaptation')
text = text.replace(needle, '#define IP_THREAD_PRIORITY                  (10)')
# The 2 KiB IP stack reached 1,648 bytes in normal OPC UA traffic (80%).
# Keep margin in the dedicated network reservation, not the UI general heap.
needle = '#define IP_STACK_SIZE                   (2 * 1024)'
if text.count(needle) != 1:
    raise SystemExit('Infineon IP stack definition changed; review adaptation')
text = text.replace(needle, '#define IP_STACK_SIZE                   (3 * 1024)')
if not output.exists() or output.read_text() != text:
    output.write_text(text)
