document.addEventListener('keydown', function (event) {
  if ((event.metaKey || event.ctrlKey) && event.key.toLowerCase() === 'k') {
    var toggle = document.querySelector('[data-md-toggle=search]');
    var input = document.querySelector('.md-search__input');
    if (input) {
      event.preventDefault();
      if (toggle && !toggle.checked) toggle.click();
      input.focus();
      input.select();
    }
  }
});

/* Interactive examples. These are small browser demos of the same states as
   the real Kestrel Music and Chat apps; the apps remain the source of truth. */
(function () {
  function ready(fn) {
    if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', fn);
    else fn();
  }

  function initMusic() {
    var root = document.querySelector('[data-kui-music]');
    if (!root) return;
    var rows = Array.prototype.slice.call(root.querySelectorAll('[data-kui-music-tracks] li'));
    var search = root.querySelector('[data-kui-music-search]');
    var title = root.querySelector('[data-kui-music-title]');
    var artist = root.querySelector('[data-kui-music-artist]');
    var art = root.querySelector('[data-kui-music-art]');
    var progress = root.querySelector('[data-kui-music-progress]');
    var toggle = root.querySelector('[data-kui-music-toggle]');
    var state = root.querySelector('[data-kui-music-state]');
    var empty = root.querySelector('[data-kui-music-empty]');
    if (!rows.length) return;
    var playing = false;
    var timer;
    var duration;
    var elapsed = 0;
    var started;
    function setDuration(row) {
      var parts = row.dataset.duration.split(':').map(Number);
      duration = parts[0] * 60 + parts[1];
    }
    setDuration(rows[0]);

    function tick() {
      var seconds = elapsed + (performance.now() - started) / 1000;
      if (seconds >= duration) {
        playing = false;
        elapsed = 0;
        paintPlaying();
        return;
      }
      progress.style.transform = 'scaleX(' + seconds / duration + ')';
      state.textContent = Math.floor(seconds / 60) + ':' +
        String(Math.floor(seconds % 60)).padStart(2, '0') + ' / ' +
        Math.floor(duration / 60) + ':' + String(duration % 60).padStart(2, '0');
    }

    function paintPlaying() {
      toggle.textContent = playing ? 'Pause' : 'Play';
      toggle.setAttribute('aria-pressed', String(playing));
      clearInterval(timer);
      started = performance.now();
      tick();
      if (playing) timer = setInterval(tick, 500);
    }

    function choose(row) {
      rows.forEach(function (item) {
        item.querySelector('button').setAttribute('aria-pressed', String(item === row));
      });
      title.textContent = row.dataset.title;
      artist.textContent = row.dataset.artist;
      if (art) art.src = art.src.replace(/kui-cover-\d+\.png$/, 'kui-cover-' + row.dataset.cover + '.png');
      setDuration(row);
      elapsed = 0;
      playing = true;
      paintPlaying();
    }

    rows.forEach(function (row) {
      row.querySelector('button').addEventListener('click', function () { choose(row); });
    });
    toggle.addEventListener('click', function () {
      if (playing) elapsed += (performance.now() - started) / 1000;
      playing = !playing;
      paintPlaying();
    });
    search.addEventListener('input', function () {
      var query = search.value.trim().toLowerCase();
      var shown = 0;
      rows.forEach(function (row) {
        var haystack = (row.dataset.title + ' ' + row.dataset.artist).toLowerCase();
        var match = !query || haystack.indexOf(query) !== -1;
        row.hidden = !match;
        if (match) shown += 1;
      });
      if (empty) empty.hidden = shown !== 0;
    });
    paintPlaying();
  }

  function initChat() {
    var root = document.querySelector('[data-kui-chat]');
    if (!root) return;
    var tabs = Array.prototype.slice.call(root.querySelectorAll('[data-kui-person]'));
    var thread = root.querySelector('[data-kui-thread]');
    var name = root.querySelector('[data-kui-chat-name]');
    var form = root.querySelector('[data-kui-chat-form]');
    var input = root.querySelector('[data-kui-chat-input]');
    var current = 'mara';
    var drafts = {};
    var threads = {
      mara: [
        ['mara', 'The postcard arrived today. The one from the lighthouse.'],
        ['me', 'I knew the slow post would win you over.'],
        ['mara', 'Are we still on for the walk on Saturday? I found a map of the old harbour path.']
      ],
      lowlands: [
        ['lowlands', 'Sent the harbour map.'],
        ['me', 'Got it. Saturday at ten?']
      ],
      juno: [
        ['juno', 'See you at the studio. I printed the new stills.']
      ],
      studio: [
        ['studio', 'Three new sketches are in.']
      ]
    };

    function bubble(from, text) {
      var node = document.createElement('div');
      node.className = 'kui-demo-bubble';
      node.dataset.from = from;
      node.textContent = text;
      return node;
    }

    function paint(key) {
      drafts[current] = input.value;
      current = key;
      input.value = drafts[key] || '';
      var messages = threads[key] || [];
      thread.replaceChildren.apply(thread, messages.map(function (message) { return bubble(message[0], message[1]); }));
      thread.scrollTop = thread.scrollHeight;
      if (name) name.textContent = tabs.find(function (tab) { return tab.dataset.kuiPerson === key; }).textContent;
    }

    tabs.forEach(function (tab) {
      tab.addEventListener('click', function () {
        tabs.forEach(function (item) { item.setAttribute('aria-pressed', String(item === tab)); });
        paint(tab.dataset.kuiPerson);
      });
    });
    form.addEventListener('submit', function (event) {
      event.preventDefault();
      var text = input.value.trim();
      if (!text) return;
      threads[current].push(['me', text]);
      thread.appendChild(bubble('me', text));
      thread.scrollTop = thread.scrollHeight;
      input.value = '';
      input.focus();
    });
    paint('mara');
  }

  ready(function () {
    initMusic();
    initChat();
  });
}());

/* Live component examples. */
(function () {
  function ready(fn) {
    if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', fn);
    else fn();
  }
  ready(function () {
    var add = document.querySelector('[data-kui-live="button"] [data-kui-live-add]');
    var count = document.querySelector('[data-kui-live="button"] [data-kui-live-count]');
    if (add && count) {
      var presses = 0;
      add.addEventListener('click', function () {
        presses += 1;
        count.textContent = 'Count ' + presses;
      });
    }
    var input = document.querySelector('[data-kui-live="input"] .kui-live-input');
    var output = document.querySelector('[data-kui-live="input"] [data-kui-live-output]');
    if (input && output) {
      input.addEventListener('input', function () {
        output.textContent = input.value ? 'You typed: ' + input.value : 'Nothing typed yet';
      });
    }
    var layout = document.querySelector('[data-kui-live="layout"]');
    var direction = layout && layout.querySelector('[data-kui-live-direction]');
    if (layout && direction) {
      direction.addEventListener('click', function () {
        var column = layout.dataset.direction === 'column';
        layout.dataset.direction = column ? 'row' : 'column';
        direction.textContent = column ? 'Switch to column' : 'Switch to row';
      });
    }
    var checkbox = document.querySelector('[data-kui-live="checkbox"] [data-kui-live-checkbox]');
    var checkboxState = document.querySelector('[data-kui-live="checkbox"] [data-kui-live-checkbox-state]');
    if (checkbox && checkboxState) {
      checkbox.addEventListener('change', function () {
        checkboxState.textContent = checkbox.checked ? 'Notifications are on' : 'Notifications are off';
      });
    }
    var rail = document.querySelector('[data-kui-live="slider"] [data-kui-live-slider-rail]');
    var fill = document.querySelector('[data-kui-live="slider"] [data-kui-live-slider-fill]');
    var sliderValue = document.querySelector('[data-kui-live="slider"] [data-kui-live-slider-value]');
    var sliderStatus = document.querySelector('[data-kui-live="slider"] [data-kui-live-slider-status]');
    if (rail && fill && sliderValue && sliderStatus) {
      var levels = ['0.0', '0.25', '0.5', '0.75', '1.0'];
      var statuses = ['Muted', 'Low', 'Medium', 'High', 'Maximum'];
      var step = 1;
      var dragging = false;
      function paintSlider(next) {
        step = Math.max(0, Math.min(4, Math.round(next)));
        fill.style.width = (step / 4 * 100) + '%';
        sliderValue.textContent = levels[step];
        sliderStatus.textContent = statuses[step];
        rail.setAttribute('aria-valuenow', String(step));
        rail.setAttribute('aria-valuetext', statuses[step]);
      }
      function fromPointer(event) {
        var rect = rail.getBoundingClientRect();
        paintSlider((event.clientX - rect.left) / rect.width * 4);
      }
      rail.addEventListener('pointerdown', function (event) {
        dragging = true;
        try { if (rail.setPointerCapture) rail.setPointerCapture(event.pointerId); } catch (error) { /* synthetic or inactive pointer */ }
        fromPointer(event);
      });
      rail.addEventListener('pointermove', function (event) { if (dragging) fromPointer(event); });
      rail.addEventListener('pointerup', function (event) { if (dragging) { fromPointer(event); dragging = false; } });
      rail.addEventListener('pointercancel', function () { dragging = false; });
      rail.addEventListener('keydown', function (event) {
        if (event.key === 'ArrowLeft' || event.key === 'ArrowDown') { event.preventDefault(); paintSlider(step - 1); }
        else if (event.key === 'ArrowRight' || event.key === 'ArrowUp') { event.preventDefault(); paintSlider(step + 1); }
        else if (event.key === 'Home') { event.preventDefault(); paintSlider(0); }
        else if (event.key === 'End') { event.preventDefault(); paintSlider(4); }
      });
      paintSlider(1);
    }
    var toggle = document.querySelector('[data-kui-live="toggle"] .kui-live-switch');
    var toggleState = document.querySelector('[data-kui-live="toggle"] [data-kui-live-toggle-state]');
    if (toggle) {
      toggle.addEventListener('click', function () {
        var on = toggle.getAttribute('aria-checked') === 'true';
        toggle.setAttribute('aria-checked', String(!on));
        if (toggleState) toggleState.textContent = on ? 'Reduced motion is off' : 'Reduced motion is on';
      });
    }
    var play = document.querySelector('[data-kui-live="motion"] [data-kui-live-play]');
    var motionState = document.querySelector('[data-kui-live="motion"] [data-kui-live-state]');
    var bar = document.querySelector('[data-kui-live="motion"] [data-kui-live-bar]');
    if (play && motionState && bar) {
      var playing = false;
      play.addEventListener('click', function () {
        playing = !playing;
        play.textContent = playing ? 'Pause' : 'Play';
        motionState.textContent = playing ? 'Playing' : 'Paused';
        bar.parentElement.setAttribute('aria-valuenow', playing ? '100' : '0');
        bar.style.transform = 'scaleX(' + (playing ? 1 : 0.003) + ')';
      });
    }
  });
}());
