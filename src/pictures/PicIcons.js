// Zirah Pictures' stroke icons on a 24-unit grid (the PicturesView and PicturesEdit boards' `ic`)
.pragma library

var ic = {
      prev: 'M15 5l-7 7 7 7', next: 'M9 5l7 7-7 7', up: 'M6 15l6-6 6 6', down: 'M6 9l6 6 6-6',
      zoomOut: 'M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20 M7.5 10.5h6',
      zoomIn: 'M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20 M7.5 10.5h6 M10.5 7.5v6',
      fit: 'M4 9V4h5 M20 9V4h-5 M4 15v5h5 M20 15v5h-5', rotL: 'M4.5 13a7.5 7.5 0 1 0 2.2-5.3 M4 4v4.5h4.5', rotR: 'M19.5 13a7.5 7.5 0 1 1-2.2-5.3 M20 4v4.5h-4.5',
      flipH: 'M12 3v18 M8 7L3 12l5 5z M16 7l5 5-5 5z', flipV: 'M3 12h18 M7 8l5-5 5 5z M7 16l5 5 5-5z',
      compare: 'M4 5h7v14H4z M13 5h7v14h-7z', play: 'M7 5v14l12-7z', pause: 'M8 5v14 M16 5v14',
      info: 'M12 4a8 8 0 1 0 0 16a8 8 0 1 0 0-16z M12 11v5 M12 8h.01', sliders: 'M4 7h10 M18 7h2 M4 17h4 M12 17h8 M16 5v4 M10 15v4',
      more: 'M5 12h1 M11.5 12h1 M18 12h1', share: 'M12 4v11 M8 8l4-4 4 4 M5 14v5h14v-5',
      trash: 'M5 7h14 M9 7V5h6v2 M7 7l1 12h8l1-12', grid: 'M4 4h7v7H4z M13 4h7v7h-7z M4 13h7v7H4z M13 13h7v7h-7z',
      find: 'M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20',
      full: 'M4 9V4h5 M15 4h5v5 M20 15v5h-5 M9 20H4v-5', unfull: 'M9 4v5H4 M20 9h-5V4 M15 20v-5h5 M4 15h5v5',
      print: 'M7 9V4h10v5 M7 16H5V9h14v7h-2 M7 13h10v7H7z', desk: 'M3 5h18v12H3z M8 21h8 M12 17v4',
      openWith: 'M14 4h6v6 M20 4l-9 9 M18 14v6H4V6h6', copy: 'M8 8h11v11H8z M5 16V5h11', rename: 'M4 20h4L19 9l-4-4L4 16z M13 7l4 4',
      folder: 'M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z', pin: 'M12 21s7-6.2 7-12a7 7 0 1 0-14 0c0 5.8 7 12 7 12z M12 7.5a1.5 1.5 0 1 0 0 3a1.5 1.5 0 1 0 0-3z',
      camera: 'M4 8h3l2-3h6l2 3h3v11H4z M12 10.5a3.5 3.5 0 1 0 0 7a3.5 3.5 0 1 0 0-7z', cal: 'M4 6h16v14H4z M4 10h16 M8 4v4 M16 4v4',
      shield: 'M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z', shieldOk: 'M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M8.5 12l2.5 2.5 4.5-5',
      eyeOff: 'M3 3l18 18 M10.6 6.1A9.6 9.6 0 0 1 12 6c5.5 0 9 6 9 6a15 15 0 0 1-2.3 3 M6.6 6.6C4.3 8.1 3 12 3 12s3.5 6 9 6a8.6 8.6 0 0 0 4.4-1.2',
      shuffle: 'M4 7h3c5 0 5 10 10 10h3 M17 4l3 3-3 3 M4 17h3c1.5 0 2.5-.8 3.4-2 M13.6 9c.9-1.2 1.9-2 3.4-2 M17 14l3 3-3 3',
      repeat: 'M4 11V9a3 3 0 0 1 3-3h12 M16 3l3 3-3 3 M20 13v2a3 3 0 0 1-3 3H5 M8 21l-3-3 3-3',
      frameBack: 'M7 5v14 M18 6l-8 6 8 6z', frameFwd: 'M17 5v14 M6 6l8 6-8 6z', skipBack: 'M6 5v14 M19 5L9 12l10 7z', skipFwd: 'M18 5v14 M5 5l10 7-10 7z',
      close: 'M6 6l12 12 M18 6L6 18', check: 'M5 12l5 5 9-10', lock: 'M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3',
      netOff: 'M3 3l18 18 M2 9a15 15 0 0 1 4.6-3 M10 4.2A15 15 0 0 1 22 9 M5 12.5a10 10 0 0 1 3.5-2.2 M13.6 10.1A10 10 0 0 1 19 12.5 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01',
      key: 'M15 4a5 5 0 1 0 0 10a5 5 0 1 0 0-10z M11.5 12.5L4 20 M7 17l2 2', prog: 'M4 5h16v14H4z M8 10l3 2-3 2 M13 15h3',
      film: 'M4 4h16v16H4z M8 4v16 M16 4v16 M4 8h4 M4 12h4 M4 16h4 M16 8h4 M16 12h4 M16 16h4',
      undo: 'M9 14L4 9l5-5 M4 9h10a6 6 0 0 1 0 12h-3', redo: 'M15 14l5-5-5-5 M20 9H10a6 6 0 0 0 0 12h3',
      crop: 'M6 2v16h16 M2 6h16v16', magic: 'M15 4V2 M15 16v-2 M8 9h2 M20 9h2 M17.8 11.8L19 13 M17.8 6.2L19 5 M3 21l9-9 M12.2 6.2L11 5',
      brush: 'M9.5 14.5L18 6a2 2 0 0 1 3 3l-8.5 8.5 M7 14c-2 0-3 1.5-3 3.5 0 1.5-1 2.5-2 2.5 2 1.5 6 1 7-1.5a2.5 2.5 0 0 0-2-4.5z',
      bandage: 'M10 3.5l10.5 10.5a3.5 3.5 0 0 1 0 5l-1.5 1.5a3.5 3.5 0 0 1-5 0L3.5 10a3.5 3.5 0 0 1 0-5L5 3.5a3.5 3.5 0 0 1 5 0z M10 12h.01 M12 10h.01 M12 14h.01 M14 12h.01',
      stamp: 'M9 3h6l-1 7h-4z M5 14h14v4H5z M7 21h10 M10 10l-1 4 M14 10l1 4', eye: 'M2 12s3.5-6 10-6 10 6 10 6-3.5 6-10 6S2 12 2 12z M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z',
      pen: 'M4 20l4-1L19 8l-3-3L5 16z', arrow: 'M5 19L19 5 M10 5h9v9', text: 'M5 6V4h14v2 M12 4v16 M9 20h6', box: 'M4 6h16v12H4z',
      blur: 'M4 7h2 M9 7h2 M14 7h2 M19 7h1 M6.5 12h2 M11.5 12h2 M16.5 12h2 M4 17h2 M9 17h2 M14 17h2 M19 17h1', resize: 'M4 14v6h6 M20 10V4h-6 M4 20l7-7 M20 4l-7 7',
      export: 'M12 15V3 M7 8l5-5 5 5 M5 13v7h14v-7', layers: 'M12 3l9 5-9 5-9-5z M3 13l9 5 9-5', wand: 'M4 20L15 9 M14 4l1 3 3 1-3 1-1 3-1-3-3-1 3-1z',
      cc: 'M3 6h18v12H3z M10.5 10.5a2 2 0 1 0 0 3 M16.5 10.5a2 2 0 1 0 0 3', audio: 'M4 9.5h3.5L12 5.6v12.8L7.5 14.5H4z M16 9a4 4 0 0 1 0 6 M18.5 6.5a7.5 7.5 0 0 1 0 11',
      speed: 'M12 20a8 8 0 1 1 8-8 M12 12l4-4', pip: 'M3 5h18v14H3z M12 12h7v5h-7z', list: 'M8 6h12 M8 12h12 M8 18h12 M4 6h.01 M4 12h.01 M4 18h.01',
      loop: 'M17 2l3 3-3 3 M3 11V9a4 4 0 0 1 4-4h13 M7 22l-3-3 3-3 M21 13v2a4 4 0 0 1-4 4H4', image: 'M4 5h16v14H4z M4 16l5-5 4 4 3-3 4 4 M15 9h.01',
      chapters: 'M4 6h16 M4 12h10 M4 18h13', bookmark: 'M7 4h10v16l-5-4-5 4z', moon: 'M20 14.5A8 8 0 1 1 9.5 4a6.5 6.5 0 0 0 10.5 10.5z', keyboard: 'M3 7h18v10H3z M7 11h.01 M11 11h.01 M15 11h.01 M8 14h8'
    };
var ellipse = 'M12 5c5 0 9 3 9 7s-4 7-9 7-9-3-9-7 4-7 9-7z';
var steps = 'M12 4a8 8 0 1 0 0 16a8 8 0 1 0 0-16z M10.5 9.5L12.5 8v8';
var line = 'M5 19L19 5';
var highlighter = 'M9 15l-4 5h6l2-2 M9 15l8-8 3 3-8 8z';
var menuDown = 'M6 9l6 6 6-6';
var sort = 'M7 4v16 M3 16l4 4 4-4 M17 20V4 M13 8l4-4 4 4';
