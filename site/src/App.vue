<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<script setup>
import { computed, ref, watchEffect } from 'vue'
import Credits from './Credits.vue'
import Install from './Install.vue'
import Languages from './Languages.vue'
import LookPicker from './LookPicker.vue'
import Plugins from './Plugins.vue'
import Tour from './Tour.vue'
import { useLanguage } from './language'
import { ACCENTS, GROUNDS } from './looks'
import { TEXTS } from './texts'

const BASE = import.meta.env.BASE_URL
const REPO = 'https://github.com/Open-Xtreme-360/open-xtreme360'

// The newest one, whatever its number.
const RELEASE = `${REPO}/releases/latest`

const { language, t } = useLanguage(TEXTS)
const accent = ref(1)
const ground = ref(0)
const look = computed(() => `${BASE}looks/${language.value}/look-${accent.value}-${ground.value}.webp`)

watchEffect(() => {
  const { top, bottom, surface } = GROUNDS[ground.value]
  const colors = { accent: ACCENTS[accent.value], top, bottom, surface }
  for (const [name, color] of Object.entries(colors)) document.documentElement.style.setProperty(`--${name}`, color)
})
</script>

<template>
  <header class="top">
    <a class="name" href="#top">Xtreme360</a>
    <nav>
      <a class="anchor" href="#tour">{{ t.nav.tour }}</a>
      <a class="anchor" href="#plugins">{{ t.nav.plugins }}</a>
      <a class="anchor" href="#install">{{ t.nav.install }}</a>
      <a class="anchor" href="#credits">{{ t.nav.credits }}</a>
      <a :href="REPO">{{ t.nav.source }}</a>
      <Languages v-model="language" />
    </nav>
  </header>

  <main id="top">
    <section class="hero front">
      <h1>{{ t.headline }}</h1>
      <p>{{ t.intro }}</p>
      <p class="actions">
        <a class="button" :href="RELEASE">{{ t.download }}</a>
        <a class="button quiet" href="#install">{{ t.guide }}</a>
      </p>
      <img class="screen" :src="look" :alt="t.screenAlt" width="1280" height="720" fetchpriority="high">
      <LookPicker v-model:accent="accent" v-model:ground="ground" :t="t" />
    </section>

    <Tour id="tour" :t="t" :language="language" />

    <Plugins id="plugins" :t="t" :language="language" />

    <Install id="install" :t="t" :repo="REPO" :release="RELEASE" />

    <Credits id="credits" :t="t" />
  </main>

  <footer>
    <p>{{ t.license }} <a :href="REPO">github.com/Open-Xtreme-360/open-xtreme360</a></p>
    <p>{{ t.disclaimer }} <a :href="`${BASE}legal/`">{{ t.legal }}</a></p>
  </footer>
</template>
