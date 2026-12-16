"""Print a guest text file: python3 readfile.py "untitled:NetScorch Preferences"."""
import sys
from ab import readfile

sys.stdout.write(readfile(sys.argv[1]).decode("mac_roman").replace("\r", "\n"))
