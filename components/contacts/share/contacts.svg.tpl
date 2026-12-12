<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512" viewBox="0 0 512 512">
  <title>Contacts</title>
  <desc>A tabbed address book with a round contact badge.</desc>
  <defs>
    <linearGradient id="badge" x1="0" y1="0" x2="1" y2="1">
      <stop stop-color="{{ icon_main }}"/>
      <stop offset="1" stop-color="{{ icon_main_end }}"/>
    </linearGradient>
  </defs>
  <g transform="translate(256 256) scale(1.12) translate(-256 -256)">
    <!-- Index tabs on the book's edge, behind the card. -->
    <g fill="{{ icon_ink }}">
      <rect x="360" y="112" width="44" height="52" rx="12"/>
      <rect x="360" y="180" width="44" height="52" rx="12"/>
      <rect x="360" y="248" width="44" height="52" rx="12"/>
    </g>
    <rect x="360" y="180" width="44" height="52" rx="12" fill="{{ icon_main }}"/>
    <!-- The card and its shadow. -->
    <rect x="96" y="76" width="284" height="360" rx="24" fill="{{ icon_shadow }}" transform="translate(0 8)"/>
    <rect x="96" y="76" width="284" height="360" rx="24" fill="{{ icon_paper }}"/>
    <g fill="{{ icon_ink }}">
      <rect x="140" y="124" width="196" height="18" rx="9"/>
      <rect x="140" y="160" width="140" height="18" rx="9"/>
      <rect x="140" y="196" width="168" height="18" rx="9"/>
    </g>
    <!-- The person, in front. -->
    <circle cx="300" cy="332" r="108" fill="{{ icon_shadow }}" transform="translate(0 8)"/>
    <circle cx="300" cy="332" r="108" fill="url(#badge)"/>
    <g fill="{{ icon_body }}" opacity=".7">
      <circle cx="300" cy="300" r="34"/>
      <path d="M232 400Q236 346 300 346Q364 346 368 400Q336 424 300 424Q264 424 232 400Z"/>
    </g>
  </g>
</svg>
