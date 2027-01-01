<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<script setup>
defineProps({ t: { type: Object, required: true }, repo: { type: String, required: true }, release: { type: String, required: true } })

const BOOT = `[Paths]
BUT_Y = Hdd:\\Aurora\\Aurora.xex
Default = Hdd:\\Xtreme360\\default.xex`
</script>

<template>
  <section class="guide">
    <h2>{{ t.installTitle }}</h2>
    <p>{{ t.installNeed }}</p>
    <ol>
      <li v-for="(step, i) in t.steps" :key="step.name">
        <span class="number" aria-hidden="true">{{ i + 1 }}</span>
        <h3>{{ step.name }}</h3>
        <p>{{ step.text }}</p>
        <a v-if="step.button" class="button" :href="release">{{ step.button }}</a>
        <code v-else>{{ step.file }}</code>
      </li>
    </ol>
    <div class="places">
      <div>
        <h3>{{ t.treeTitle }}</h3>
        <p class="root">Hdd1:\</p>
        <dl>
          <template v-for="[folder, what] in t.tree" :key="folder">
            <dt>{{ folder }}</dt>
            <dd>{{ what }}</dd>
          </template>
        </dl>
      </div>
      <div>
        <h3>{{ t.bootTitle }}</h3>
        <p>{{ t.bootText }}</p>
        <pre><code>{{ BOOT }}</code></pre>
        <p class="note">{{ t.bootNote }}</p>
      </div>
    </div>
    <p class="actions">
      <a class="button" :href="`${repo}/blob/main/docs/${t.guideFile}`">{{ t.fullGuide }}</a>
      <a class="button quiet" :href="`${repo}/blob/main/docs/${t.pluginFile}`">{{ t.plugins }}</a>
      <a class="button quiet" :href="`${repo}/issues`">{{ t.issues }}</a>
    </p>
  </section>
</template>
