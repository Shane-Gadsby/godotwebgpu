# Animation timeline

`run.sh` clicks the loop button, and points at add track, the track filter and the length field, in a windowed editor under Xvfb.
The markers are drawn over the whole timeline, and the editor sends a click to what is drawn on top, so
`AnimationMarkerEdit::has_point()` leaves both ends of the timeline to the buttons there.
