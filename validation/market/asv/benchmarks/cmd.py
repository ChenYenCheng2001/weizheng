import os, subprocess
CMD = os.environ["BENCH_CMD"].split("|")
def time_cmd():
    subprocess.run(CMD, stdout=subprocess.DEVNULL, check=True)
