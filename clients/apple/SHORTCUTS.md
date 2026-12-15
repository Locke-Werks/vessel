# Mac client shortcuts

| Chord | Action |
| --- | --- |
| Ctrl+Option | Release the pointer lock. Click the stream to lock it again. |
| Ctrl+Option+Shift+D | Disconnect. The session keeps running on the host. |
| Ctrl+Option+Shift+Q | Quit session. Stops the stream and ends the app on the host. |
| Ctrl+Option+Shift+S | Open or close the settings sheet. Escape also closes it. |
| Ctrl+Option+Shift+F | Toggle full screen. |
| Ctrl+Option+Shift+M | Toggle the microphone. |
| Ctrl+Option+Shift+C | Toggle the camera. |

The same actions are in the Session menu, which is reachable once the pointer is released.

Every other key combination goes to the host. By default keys pass through position for position: Command is the Windows key and Ctrl is Ctrl, so Ctrl+C on the Mac is Ctrl+C on Windows. Turn on Command sends Ctrl in settings to make Cmd+C copy on the host instead, with Ctrl acting as the Windows key.

Disconnect only closes the stream on this Mac. The app and its virtual display stay up on the host, and reconnecting picks up where you left off. Quit session also tells the host to close the app, which tears down the virtual display it created for this client.

Settings (camera and microphone switches and sources, Command sends Ctrl) are remembered between sessions.

The camera and microphone sources default to the Mac's built-in devices rather than the system default, so a pair of AirPods stays on its high-quality output profile while the built-in microphone is what the host hears. Pick System default to follow the system input instead. A saved device that is not connected when the session starts falls back to the built-in one, then the system default, and a toast says which. Changing the microphone mid-session swaps only the audio input.

The camera is captured at 1280x720, 30 fps, with the frame rate pinned. In dim light the picture gets darker rather than slower.
