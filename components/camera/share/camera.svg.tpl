<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512" viewBox="0 0 512 512">
  <title>Camera</title>
  <desc>A camera seen from the front: a dark body with a lilac shutter button and a pale flash window, and a lens in the main color with a dark aperture, each piece with a hard shadow, on a transparent background.</desc>
  <defs>
    <linearGradient id="lens" x1="0" y1="0" x2="1" y2="1">
      <stop stop-color="{{ icon_main }}"/>
      <stop offset="1" stop-color="{{ icon_main_end }}"/>
    </linearGradient>
  </defs>
  <g transform="translate(256 256) scale(1.2) translate(-256 -252)">
    <!-- The shutter button, behind the body's top edge. -->
    <rect x="116" y="112" width="76" height="44" rx="14" fill="{{ icon_shadow }}" transform="translate(0 8)"/>
    <rect x="116" y="112" width="76" height="44" rx="14" fill="{{ icon_mark }}"/>
    <!-- The body with its viewfinder hump; one hard shadow, as Hype's slides. -->
    <path d="M84 162Q84 140 106 140H206L226 112Q232 104 242 104H318Q328 104 334 112L354 140H406Q428 140 428 162V362Q428 384 406 384H106Q84 384 84 362Z" fill="{{ icon_shadow }}" transform="translate(0 8)"/>
    <path d="M84 162Q84 140 106 140H206L226 112Q232 104 242 104H318Q328 104 334 112L354 140H406Q428 140 428 162V362Q428 384 406 384H106Q84 384 84 362Z" fill="{{ icon_body }}" stroke="{{ icon_edge }}" stroke-width="3"/>
    <!-- The flash window and a line of lettering. -->
    <rect x="358" y="168" width="44" height="24" rx="10" fill="{{ icon_paper }}"/>
    <rect x="110" y="172" width="56" height="16" rx="8" fill="{{ icon_edge }}"/>
    <!-- The lens: a ring, the glass, the aperture and a glint. -->
    <circle cx="256" cy="262" r="96" fill="{{ icon_shadow }}" transform="translate(0 8)"/>
    <circle cx="256" cy="262" r="96" fill="{{ icon_edge }}"/>
    <circle cx="256" cy="262" r="76" fill="url(#lens)"/>
    <circle cx="256" cy="262" r="38" fill="{{ icon_body }}"/>
    <circle cx="232" cy="238" r="12" fill="{{ icon_paper }}" opacity=".85"/>
  </g>
</svg>
