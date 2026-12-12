<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512" viewBox="0 0 512 512">
  <title>Messages</title>
  <desc>Two overlapping conversation bubbles.</desc>
  <defs>
    <linearGradient id="sent" x1="0" y1="0" x2="1" y2="1">
      <stop stop-color="{{ icon_main }}"/>
      <stop offset="1" stop-color="{{ icon_main_end }}"/>
    </linearGradient>
  </defs>
  <g transform="translate(256 256) scale(1.2) translate(-256 -256)">
    <!-- The received bubble, behind the reply. -->
    <path d="M100 96H324Q348 96 348 120V236Q348 260 324 260H164L112 300V260H100Q76 260 76 236V120Q76 96 100 96Z" fill="{{ icon_shadow }}" transform="translate(0 8)"/>
    <path d="M100 96H324Q348 96 348 120V236Q348 260 324 260H164L112 300V260H100Q76 260 76 236V120Q76 96 100 96Z" fill="{{ icon_paper }}"/>
    <g fill="{{ icon_ink }}">
      <rect x="112" y="136" width="196" height="18" rx="9"/>
      <rect x="112" y="172" width="156" height="18" rx="9"/>
      <rect x="112" y="208" width="104" height="18" rx="9"/>
    </g>
    <!-- The sent bubble, in front. -->
    <path d="M188 236H412Q436 236 436 260V364Q436 388 412 388H400V428L348 388H188Q164 388 164 364V260Q164 236 188 236Z" fill="{{ icon_shadow }}" transform="translate(0 8)"/>
    <path d="M188 236H412Q436 236 436 260V364Q436 388 412 388H400V428L348 388H188Q164 388 164 364V260Q164 236 188 236Z" fill="url(#sent)"/>
    <g fill="{{ icon_body }}" opacity=".55">
      <rect x="200" y="276" width="200" height="18" rx="9"/>
      <rect x="200" y="312" width="140" height="18" rx="9"/>
    </g>
  </g>
</svg>
