# Animation timeline

`run.sh` clicks the loop button, and points at add track, the track filter and the length field, in a windowed editor under Xvfb.
The markers are drawn over the whole timeline, and the editor sends a click to what is drawn on top, so
`AnimationMarkerEdit::has_point()` leaves both ends of the timeline to the buttons there.

It then switches the timeline between Seconds, FPS and Milliseconds (board task 464): the length, step, playhead and a key's time must
show the same moment in each, and a number typed in milliseconds must be stored in seconds.
