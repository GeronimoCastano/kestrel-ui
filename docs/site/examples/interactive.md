# Try the examples

Try the controls without signing in. The player simulates playback silently.
Your messages and drafts stay in this tab until you reload the page.
[See the native apps](#the-real-apps) below.

<div class="kui-demo" data-kui-music data-playing="false">

<div class="kui-demo-head">
<div>
<span class="kui-demo-kicker">Kestrel Music</span>
<h3>Search and play a track</h3>
</div>
<label class="kui-demo-search">Search the shelf
<input type="search" data-kui-music-search placeholder="Try Harbor" autocomplete="off">
</label>
</div>

<div class="kui-demo-body">

<ul class="kui-demo-tracks" data-kui-music-tracks>
<li data-title="Harbor Lights" data-artist="Mara Vell" data-cover="0" data-duration="3:42">
<button class="kui-demo-track" type="button" aria-pressed="true">
<img class="kui-demo-cover" src="../../assets/shots/kui-cover-0.png" alt="" width="56" height="56">
<span class="kui-demo-meta"><strong>Harbor Lights</strong><small>Mara Vell</small></span>
<span class="kui-demo-time">3:42</span>
</button>
</li>
<li data-title="Paper Rooms" data-artist="The Lowlands" data-cover="1" data-duration="4:16">
<button class="kui-demo-track" type="button" aria-pressed="false">
<img class="kui-demo-cover" src="../../assets/shots/kui-cover-1.png" alt="" width="56" height="56" loading="lazy">
<span class="kui-demo-meta"><strong>Paper Rooms</strong><small>The Lowlands</small></span>
<span class="kui-demo-time">4:16</span>
</button>
</li>
<li data-title="Quiet Rivers" data-artist="Juno Park" data-cover="2" data-duration="2:58">
<button class="kui-demo-track" type="button" aria-pressed="false">
<img class="kui-demo-cover" src="../../assets/shots/kui-cover-2.png" alt="" width="56" height="56" loading="lazy">
<span class="kui-demo-meta"><strong>Quiet Rivers</strong><small>Juno Park</small></span>
<span class="kui-demo-time">2:58</span>
</button>
</li>
<li data-title="Golden Hours" data-artist="Orbit Club" data-cover="3" data-duration="3:31">
<button class="kui-demo-track" type="button" aria-pressed="false">
<img class="kui-demo-cover" src="../../assets/shots/kui-cover-3.png" alt="" width="56" height="56" loading="lazy">
<span class="kui-demo-meta"><strong>Golden Hours</strong><small>Orbit Club</small></span>
<span class="kui-demo-time">3:31</span>
</button>
</li>
</ul>
<p data-kui-music-empty hidden>No tracks match that search.</p>

<div class="kui-demo-now">
<small>Now playing</small>
<img class="kui-demo-cover" data-kui-music-art src="../../assets/shots/kui-cover-0.png" alt="" width="56" height="56">
<strong data-kui-music-title>Harbor Lights</strong>
<span data-kui-music-artist>Mara Vell</span>
<div class="kui-demo-progress" aria-hidden="true"><i data-kui-music-progress></i></div>
<div class="kui-demo-controls">
<button type="button" data-kui-music-toggle aria-pressed="false">Play</button>
<span data-kui-music-state>Paused</span>
</div>
</div>

</div>
</div>

<div class="kui-demo" data-kui-chat>

<div class="kui-demo-head">
<div>
<span class="kui-demo-kicker">Kestrel Chat</span>
<h3>Pick a conversation, send a message</h3>
</div>
</div>

<div class="kui-demo-chat">
<div class="kui-demo-people">
<button type="button" class="kui-demo-person" data-kui-person="mara" aria-pressed="true">Mara Vell</button>
<button type="button" class="kui-demo-person" data-kui-person="lowlands" aria-pressed="false">The Lowlands</button>
<button type="button" class="kui-demo-person" data-kui-person="juno" aria-pressed="false">Juno Park</button>
<button type="button" class="kui-demo-person" data-kui-person="studio" aria-pressed="false">Studio notes</button>
</div>
<p class="kui-caption">With <strong data-kui-chat-name>Mara Vell</strong></p>
<div class="kui-demo-thread" data-kui-thread aria-live="polite">
<div class="kui-demo-bubble" data-from="mara">The postcard arrived today. The one from the lighthouse.</div>
</div>
<form class="kui-demo-compose" data-kui-chat-form>
<label class="kui-demo-visually-hidden" for="kui-demo-message">Message</label>
<input id="kui-demo-message" data-kui-chat-input placeholder="Write a message..." autocomplete="off">
<button type="submit">Send</button>
</form>
</div>

</div>

## The real apps

<div class="kui-shot-grid">
<figure class="kui-figure kui-reveal">
<img src="../../assets/shots/kmusic-playing.jpg" alt="Kestrel Music in dark mode with Harbor Lights playing and the lyrics visible in the side panel.">
<figcaption><a href="../../samples/kmusic/">Kestrel Music</a> shows lyrics alongside the library.</figcaption>
</figure>
<figure class="kui-figure kui-reveal">
<img src="../../assets/shots/chat-composed.jpg" alt="Kestrel Chat with the composed message added as a lime outgoing bubble and the draft cleared.">
<figcaption><a href="../../samples/chat/">Kestrel Chat</a> adds a sent message to the thread.</figcaption>
</figure>
<figure class="kui-figure kui-reveal">
<img src="../../assets/shots/kmusic-search.jpg" alt="Kestrel Music search results after typing the word lights.">
<figcaption><a href="../../samples/kmusic/">Music search</a> shows three matching songs.</figcaption>
</figure>
<figure class="kui-figure kui-reveal">
<img src="../../assets/shots/chat-search.jpg" alt="Kestrel Chat search results for the word map.">
<figcaption><a href="../../samples/chat/">Chat search</a> finds matching messages as you type.</figcaption>
</figure>
</div>
