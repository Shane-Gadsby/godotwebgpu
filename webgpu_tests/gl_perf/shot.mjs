// A screenshot of a WebGL 2 export's canvas at full size (1280x720 window: the page is shown whole), for pixel parity of a
// change. node shot.mjs --dir <site> --scene "ramps=lit&fixed_n=40" --out a.png [--wait 6000]
import { open, arg, sleep, ready } from './gl_lib.mjs';
const b = await open(arg('dir'), arg('scene', ''), { uncapped: false, size: arg('size', '1280x720') });
await ready(b, +arg('wait', 6000));
await b.page.screenshot({ path: arg('out', 'shot.png') });
await b.close();
