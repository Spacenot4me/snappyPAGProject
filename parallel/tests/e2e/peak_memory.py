"""Runs a command and saves its peak memory in KiB: FOLDER COMMAND..."""

import os
import resource
import subprocess
import sys
from pathlib import Path

code = subprocess.call(sys.argv[2:])
peak = resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss
Path(sys.argv[1], os.environ["OMPI_COMM_WORLD_RANK"]).write_text(str(peak))
sys.exit(code)
