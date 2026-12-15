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

Every other key combination goes to the host. By default Cmd and Ctrl are swapped, so Cmd+C on the Mac is Ctrl+C on Windows and Ctrl acts as the Windows key. Turn the swap off in settings to pass keys through position for position.

Disconnect only closes the stream on this Mac. The app and its virtual display stay up on the host, and reconnecting picks up where you left off. Quit session also tells the host to close the app, which tears down the virtual display it created for this client.

Settings (camera, microphone, Cmd and Ctrl swap) are remembered between sessions.
