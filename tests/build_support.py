"""Use the application's Makefile source list for current regression builds."""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
text = (ROOT / 'Makefile').read_text().replace('\\\n', ' ')
source_line = re.search(r'^SRCS\s*=\s*(.*)$', text, re.MULTILINE).group(1)
SOURCES = [Path(path).stem for path in source_line.split()]
