import json
import time


def log(event: str, **fields: object) -> None:
    print(json.dumps({"level": "info", "ts": int(time.time() * 1000), "event": event, **fields}), flush=True)
