"""Optional Windows client for ZeroPlayer Playback API v1 (requires pywin32)."""
import json
import math

import pythoncom

_CLSID = "{79875838-C719-4FEE-9383-7EA9164BA497}"


class Player:
    """Use on the connecting COM-initialized thread. Closing releases only this client."""

    def __init__(self):
        active = pythoncom.GetActiveObject(pythoncom.MakeIID(_CLSID))
        self._api = active.QueryInterface(pythoncom.IID_IDispatch)

    def close(self):
        self._api = None

    def __enter__(self):
        return self

    def __exit__(self, exc_type, exc_value, traceback):
        self.close()

    def _call(self, method, *args):
        if self._api is None:
            raise RuntimeError("ZeroPlayer client is closed")
        return self._api.Invoke(method, 0, pythoncom.DISPATCH_METHOD, True, *args)

    def state(self):
        return json.loads(self._call(1))

    def open_media(self, path):
        """Return the requested media ID, or an empty string if the request was rejected."""
        return self._call(2, str(path))

    def set_paused(self, media_id, paused):
        if not isinstance(paused, bool):
            raise TypeError("paused must be a bool")
        return self._call(3, media_id, paused)

    def step_frame(self, media_id, backward=False):
        if not isinstance(backward, bool):
            raise TypeError("backward must be a bool")
        return self._call(5, media_id, backward)

    def seek(self, media_id, seconds):
        seconds = float(seconds)
        if not math.isfinite(seconds) or seconds < 0:
            raise ValueError("seconds must be finite and nonnegative")
        return self._call(4, media_id, seconds)


if __name__ == "__main__":
    with Player() as player:
        print(json.dumps(player.state(), ensure_ascii=False, indent=2))
