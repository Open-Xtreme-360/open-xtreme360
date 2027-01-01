<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<script setup>
import Languages from '../Languages.vue'
import { useLanguage } from '../language'
import { COMMON, PLUGINS } from './texts'

const props = defineProps({ id: { type: String, required: true } })

const HOME = import.meta.env.BASE_URL
const OTHERS = Object.keys(PLUGINS).filter((id) => id !== props.id)
const REPO = `https://github.com/Open-Xtreme-360/open-xtreme360-${PLUGINS[props.id].repo}`
const { language, t } = useLanguage(PLUGINS[props.id])
</script>

<template>
  <header class="top">
    <a class="name" :href="HOME">Xtreme360</a>
    <nav>
      <a class="anchor" href="#use">{{ COMMON[language].use }}</a>
      <a :href="REPO">GitHub</a>
      <Languages v-model="language" />
    </nav>
  </header>

  <main>
    <section class="hero">
      <div class="pitch">
        <h1>{{ t.headline }}</h1>
        <p>{{ t.intro }}</p>
      </div>
      <img class="screen" :src="`${HOME}plugins/${language}/${id}.webp`" :alt="t.screenAlt" width="1280" height="720" fetchpriority="high">
      <p v-if="t.credit" class="note credit">{{ t.credit }}</p>
    </section>

    <section id="use">
      <h2>{{ COMMON[language].use }}</h2>
      <div class="install">
        <ol>
          <li v-for="step in t.steps" :key="step.name">
            <h3>{{ step.name }}</h3>
            <p>{{ step.text }}</p>
          </li>
        </ol>
        <div class="tree">
          <dl>
            <template v-for="[name, what] in t.facts" :key="name">
              <dt>{{ name }}</dt>
              <dd>{{ what }}</dd>
            </template>
          </dl>
        </div>
      </div>
      <p>{{ t.limits }}</p>
      <p class="actions">
        <a class="button" :href="`${HOME}#install`">{{ COMMON[language].launcher }}</a>
        <a v-for="other in OTHERS" :key="other" class="button quiet" :href="`${HOME}${other}/`">{{ PLUGINS[other][language].name }}</a>
      </p>
    </section>
  </main>

  <footer>
    <p>{{ COMMON[language].license }} <a :href="REPO">{{ REPO.slice(8) }}</a></p>
    <p>{{ COMMON[language].disclaimer }} <a :href="`${HOME}legal/`">{{ COMMON[language].legal }}</a></p>
  </footer>
</template>
