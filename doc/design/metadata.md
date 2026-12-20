# Changing metadata

Capture times, locations and removing metadata, without encoding the picture again. Showing metadata is
in [viewing.md](viewing.md).

## Time, and removing metadata

* Edit > Metadata shows each file's time before applying a change. Converting to a time zone
  preserves the instant. Assigning an offset preserves the camera's clock reading and can
  insert an offset tag. A conversion with the camera's zone left blank uses the file's
  offset, or else the computer's own zone, as an old camera without an offset most likely
  kept local time; the field's hint says so, and a zone typed overrides both. Ambiguous or
  skipped local times require a fixed offset. Drift correction adds the same
  number of seconds to every file. Interpolating between the earliest and latest file was
  dropped: a camera's drift is better corrected as one offset, and the second value was a
  setting few would understand. The preview marks files with no capture time and omits
  them from the write.
* The zone fields suggest zones as they are typed (`SuggestField`), best fit first, and Enter
  or a click puts the name in; anything else typed stays, as an offset must. The list is Qt's
  own (`QTimeZone::availableTimeZoneIds`), not one written here, as it is exactly what the
  fields accept on that system. A city's zone is shown and matched with its country, since
  zones are named by one city: "germ" finds Europe/Berlin, there being no Europe/Germany. A
  name without an area keeps none, as Qt gives CET Belgium's. The list differs by system: on
  Windows Qt lists cities and `UTC+01:00` and the like, while CET or US/Pacific, not listed,
  still work when typed; Linux lists those too. `Etc/GMT+1` and its kind are left out,
  their sign being POSIX's, the opposite of what it looks like. Text starting with a digit,
  `+` or `-` suggests nothing, so a typed offset is never replaced. Offsets and summer time are
  not shown beside the names: a zone's offset depends on the date, which the conversion
  already handles. Of the abbreviations, CET, EET and WET work and follow summer time; CEST,
  PST and PDT are not zones; EST is a fixed -05:00 all year, not New York's.
* Set File Date to Time Taken gives the file's modification time the photo's moment, as copying and
  editing lose it and file managers, backups and our own sorting go by it. The moment is found as
  for a conversion: a zone typed, else the file's offset, else the computer's zone with the summer
  time of that day. The content is not written, so no original is kept, and the thumbnails on disk
  are told of the new time rather than made again. Less than two seconds apart counts as the same,
  as FAT keeps even seconds only.
* Time edits target the viewer's TIFF page for a single viewed file and page one in a
  browser selection. Removal covers the top-level TIFF pages. It removes EXIF and XMP,
  and supported descriptive fields, while preserving the color profile and orientation.
  Geolocation removal scrubs the EXIF GPS directory and removes GPS properties by XMP
  namespace. Unsafe or unsupported metadata layouts are reported in the preview.
* A shared EXIF editor patches TIFF directories, keeping other values at their original
  offsets. Container writers copy the encoded image data for JPEG, PNG, WebP, JPEG XL,
  and TIFF. JPEG XL files with original-JPEG reconstruction data are protected because
  replacing metadata can invalidate that reconstruction.
* EXIF in a JPEG must fit one marker of 64 KB, and some cameras (a Fuji X100V) pad it to
  nearly that with bytes after the thumbnail that nothing points to. Before directories are
  appended, the block is cut after the last byte its directories, values and thumbnail
  reach, so a position or time still fits. MakerNote offsets hold, as nothing before the
  cut moves; a block whose structure is not understood throughout is left whole.
* Data after a JPEG's end is protected only when something may point into it: an MPF
  index, XMP that describes a container, motion photo or gain map, or the signature of a
  JPEG or MP4 inside it. Such files are refused, as an edit could move or drop the
  attachment. Other data, such as a phone's debug record, has no links to break: it is
  copied whole when the time changes, and dropped with all metadata. It cannot be read for
  location, so it is dropped with the location too, but does not alone make a file
  changed. A camera settings record whose fields are known to hold no location stays.
  Why not refuse all unknown data: a Pixel appends some to every photo.
* Extended XMP, the pieces of a packet over 64 KB, is linked to the main packet by a
  digest of its own content, so it stays valid while the main packet is edited. It is kept
  when the time changes or location is removed, and goes with all metadata. Location
  removal refuses files with location in extended XMP. It also rejects gaps and
  overlaps before allocating space for the packet.
* The dialog has no Preview button, and reads only what it shows. As it opens, a time edit
  reads each file's capture time, from only the start of a JPEG, up to its image data
  (other formats whole, as their EXIF may come anywhere): a few tens of kilobytes a photo
  rather than the whole file, which matters on a slow disk or a network folder. Every
  file's time is needed: each has its own recorded offset, and matching photos to a GPX
  track will need them all. A change of a setting works out the new times from those read,
  at once and without a file job; a zone being typed waits for a pause. A removal has
  nothing to show and reads nothing. A read asked for while another file job runs waits
  for it, rather than being dropped and leaving Apply disabled for good.
* Whether a file can be changed, which needs all of it (data after a JPEG's end, an
  attachment), is found by Apply. Each file is written on its own, atomically, so a
  failure leaves it as it was and the others changed; there is no rollback, which would
  need a backup of each and could fail as the write did. Apply names the files it could
  not change and selects them, so that trying again acts on those alone: a drift
  correction applied again to the whole selection would move the others twice. A file
  with nothing to remove is left as it is and is not a failure.
* The metadata editor uses a resizable window that remembers its size, 520 by 360 the
  first time: room for a list of files, without covering the screen. The preview takes
  the available space, wraps long names and messages, and displays the original and
  proposed times on separate lines, in a column of their own so that they line up.
* A file job completes each replacement atomically and checks its size and modification
  time against the preview before committing.

## Location from a GPX track

* Setting a location writes a GPS directory of its own: version 2.3, latitude and longitude
  as degrees, minutes and seconds to a ten-thousandth (a few millimetres), and the altitude
  when known, in centimetres. It inserts an EXIF block where there is none. A position the
  file had is removed first by the same code as Remove Geolocation, in EXIF and in XMP, so
  the old one does not stay behind as unused bytes; the old fix's other GPS fields (its
  time, accuracy, direction) go with it, as they described that fix.
* Geotagging places a photo's moment, in UTC, on the track: one or more recordings merged
  and sorted by time. Between two fixes up to a minute apart, the position is interpolated.
  Between two further apart, a pause or a lost signal, it is only when both ends lie within
  200 metres; otherwise the path is unknown and the photo is left without a position,
  rather than given one along a line nobody walked. Real tracks showed why so far: pauses
  stayed within 30 metres, but sparse logging while walking slowly left steps of a few
  minutes over 60 to 120 metres, where a photo is at worst half a step off, better than
  the drift common in geotagged photos. Nothing is
  extrapolated beyond the first or last fix. Both limits are constants until real tracks
  show they need to be settings.
* GPX is read with Qt's XML stream reader, so no new library. Only track points count:
  routes and waypoints are plans, not where someone was and when. A point without a time
  cannot be matched; a file with none, as a map site exports a planned route, is reported
  as such rather than matching nothing in silence. A time without a zone is UTC, as GPX
  prescribes. Extensions (heart rate, cadence) are skipped.
* Add Location from GPX is a metadata dialog like the time edits: it reads each photo's
  capture time and whether it has a position, from the start of a JPEG, and matches again
  at once on every change of setting. A photo's moment is its camera time in the zone typed,
  or else its EXIF offset, or else local time, as for Change Time Zone, plus the seconds the
  clock was off. A photo with a position keeps it unless Replace is ticked, off by default, as one
  set by the phone or by hand is likely better than a track's. Several GPX files make one
  track. A photo off the track says how far before or after it lies, which shows a wrong
  zone or clock at a glance. Whether a photo has a position is read from EXIF only; one in
  XMP alone is replaced, as the edit removes XMP's position with EXIF's.
* The geotagging dialog draws the track beside the photos, with no map: a map needs tiles
  from a service, with its terms and a network connection, while the shape alone shows what
  matters, whether the photos fall along the walk or bunch at one end, as a wrong zone or
  clock makes them. The track is flattened around its start (equirectangular), true within
  a fraction of a percent over a day's walk or drive; north is up, the scale the same both
  ways, with a scale bar of a round distance. The steps where photos are not placed are
  dashed, by the same rule as the matching.

## The original is kept

* An edit in place, a lossless rotation or a metadata edit, keeps the file as it was beside
  it, as photo.jpg_original, unless turned off in Settings, Behaviour. The checks refuse what
  the editors do not understand, but a bug could still write a file that looks whole and
  lost something, such as a maker note's offsets. The name is exiftool's, so its
  -restore_original and -delete_original work on it. The first original is kept, so after
  several edits it is still the file as it came. It is a hard link made before the atomic
  rename, which copies nothing, or a copy with the same time where the disk has no hard
  links, as FAT and exFAT; the writers themselves are unchanged. If it cannot be made, the
  file is not edited. Saving an edited picture and JPEG XL repacking are not covered: one is
  asked for, the other writes a new file and checks it restores.
