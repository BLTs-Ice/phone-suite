<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512" viewBox="0 0 512 512">
  <title>Phone</title>
  <desc>A handset and two sound waves on a round button.</desc>
  <defs>
    <linearGradient id="button" x1="0" y1="0" x2="1" y2="1">
      <stop stop-color="{{ icon_main }}"/>
      <stop offset="1" stop-color="{{ icon_main_end }}"/>
    </linearGradient>
    <!-- The handset: earpiece at the top left, mouthpiece at the bottom right,
         joined by a curved grip. -->
    <path id="handset" d="M150 136Q164 122 182 128L226 146Q244 154 240 174L230 214Q226 228 214 236L198 246Q226 304 266 314L276 298Q284 286 298 282L338 272Q358 268 366 286L384 330Q390 348 376 362L350 388Q330 406 300 402Q210 388 158 316Q114 254 112 196Q112 168 128 152Z"/>
  </defs>
  <!-- The button and its shadow. -->
  <circle cx="256" cy="264" r="200" fill="{{ icon_shadow }}"/>
  <circle cx="256" cy="256" r="200" fill="url(#button)"/>
  <use href="#handset" fill="{{ icon_body }}" transform="translate(-6 10)"/>
  <!-- Sound waves from the earpiece. -->
  <g fill="none" stroke="{{ icon_body }}" stroke-width="22" stroke-linecap="round" transform="translate(-6 10)">
    <path d="M286 178Q314 186 322 214"/>
    <path d="M292 130Q356 144 370 208"/>
  </g>
</svg>
