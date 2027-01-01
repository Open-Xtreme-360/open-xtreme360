<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<script setup>
import { computed, nextTick, ref } from 'vue'
import { PLUGINS } from './plugins/texts'
import { screen } from './screens'
import { TEXTS as SERVER } from './server/texts'

const props = defineProps({ t: { type: Object, required: true }, language: { type: String, required: true } })

const BASE = import.meta.env.BASE_URL
const GITHUB = 'https://github.com/Open-Xtreme-360/open-xtreme360-'

const cards = computed(() => {
  const plugins = Object.entries(PLUGINS).map(([id, plugin]) => {
    const { name, intro, short, steps, facts, limits, screenAlt } = plugin[props.language]
    return { id, name, intro, short, steps, facts, limits, alt: screenAlt, picture: `${BASE}plugins/${props.language}/${id}.webp`, repo: GITHUB + plugin.repo }
  })
  const { steps, tree, note } = SERVER[props.language]
  return [...plugins, { id: 'server', ...props.t.serverCard, steps, facts: tree, limits: note, picture: screen('games-offer-there', props.language), repo: `${GITHUB}server` }]
})

const open = ref(null)
const dialog = ref(null)
const shown = computed(() => cards.value.find((card) => card.id === open.value))

function show(event, id) {
  // A new tab still gets the whole page.
  if (event.ctrlKey || event.metaKey || event.shiftKey) return
  event.preventDefault()
  open.value = id
  nextTick(() => {
    dialog.value.showModal()
    dialog.value.scrollTop = 0
  })
}
</script>

<template>
  <section class="plugins">
    <h2>{{ t.pluginsTitle }}</h2>
    <p>{{ t.pluginsText }}</p>
    <ul>
      <li v-for="(card, i) in cards" :key="card.id">
        <a :href="`${BASE}${card.id}/`" @click="show($event, card.id)">
          <img :src="card.picture" alt="" width="1280" height="720" loading="lazy">
          <div>
            <h3>{{ card.name }}</h3>
            <p>{{ card.short }}</p>
            <p v-if="i === 0" class="chips"><span v-for="[name] in card.facts" :key="name">{{ name }}</span></p>
          </div>
        </a>
      </li>
    </ul>

    <dialog ref="dialog" aria-labelledby="card-name" @click.self="dialog.close()" @close="open = null">
      <article v-if="shown">
        <img :src="shown.picture" :alt="shown.alt" width="1280" height="720">
        <div class="about">
          <h3 id="card-name">{{ shown.name }}</h3>
          <p>{{ shown.intro }}</p>
          <div class="use">
            <ol>
              <li v-for="step in shown.steps" :key="step.name"><strong>{{ step.name }}.</strong> {{ step.text }}</li>
            </ol>
            <dl>
              <template v-for="[name, what] in shown.facts" :key="name">
                <dt>{{ name }}</dt>
                <dd>{{ what }}</dd>
              </template>
            </dl>
          </div>
          <p class="note">{{ shown.limits }}</p>
          <p class="actions">
            <a class="button" :href="`${BASE}${shown.id}/`">{{ t.cardPage }}</a>
            <a class="button quiet" :href="shown.repo">GitHub</a>
            <button type="button" class="button quiet" @click="dialog.close()">{{ t.cardClose }}</button>
          </p>
        </div>
      </article>
    </dialog>
  </section>
</template>
