/**
 * Chapter 1 quest strings of the dark remake (package 1B part 2, narrative; S7 with Wave 3): the quests' names, quest-log lines,
 * offers, progress lines (K1 `progressKey`) and turn-in lines, the objective targets and clue notes, the labelled reward
 * choices (K1 `rewards.choiceLabels`), the escort and the defend target. Source: Docs/dark-remake/chapter1.md §5-7,
 * §18; voice: story-bible.md §11 (zh limits: offer <= 70, progress and complete <= 50 code points). The quest-log lines
 * (`.desc`) are this package's; chapter1.md gives none.
 *
 * Each key maps to [zh-CN, en]; ./zh-CN.ts and ./en.ts take one column each (see ./ch1World.ts).
 */
export const CH1_QUEST_STRINGS: Readonly<Record<string, readonly [zhCN: string, en: string]>> = {
  // ── The eleven quests (chapter1.md §5-6): name, quest-log line, the giver's offer, its line while the quest is
  // active (`progressKey`, K1) and the turn-in line ──
  'data.quest.q_rf_burial_detail.name': ['收尸队', 'The Burial Detail'],
  'data.quest.q_rf_burial_detail.desc': ['收尸队十个人黄昏出了门，再没回来。去东边的埋骨壕，放倒还站着的四名复起步卒。',
    'Ten men of the burial detail went out at dusk and never came back. Go east to the trenches and put down the four who are still standing.'],
  'data.quest.q_rf_burial_detail.offer': ['收尸队黄昏时出了门，带着一盏灯。一个时辰前，那盏灯不动了。去东边的埋骨壕。要是他们站起来了……别犹豫。',
    "The burial detail went out at dusk with one lantern. An hour ago the lantern stopped moving. Go east to the trenches. If they're standing... don't hesitate."],
  'data.quest.q_rf_burial_detail.progress': ['灯还在壕沟里。人，一个都没回来。',
    "The lantern's still in the trench. Not one of them came back."],
  'data.quest.q_rf_burial_detail.complete': ['十个人，我弟弟是第七个。……去找神父吧，他想看看你的手。',
    'Ten men. My brother was the seventh. ...Go to the chaplain. He wants to see your hand.'],
  'data.quest.q_rf_gnawed_field.name': ['啃食之野', 'The Gnawed Field'],
  'data.quest.q_rf_gnawed_field.desc': ['城下麦田里，啃冢者在吃后卫营的尸体。杀十二只，再找到那个摇钟叫它们开饭的东西。',
    'In the wheat below the walls, gravegnawers are eating the rearguard. Kill twelve, then find the thing that rings them to supper.'],
  'data.quest.q_rf_gnawed_field.offer': ['后卫营死在城下的麦田里。现在有东西在吃他们。被啃掉的，就再也埋不了了。',
    'The rearguard died in the wheat below our walls. Now something is eating them. What gets eaten can never be buried.'],
  'data.quest.q_rf_gnawed_field.progress': ['听见那钟声没有？不是我们的钟。', "Do you hear that bell? It isn't ours."],
  'data.quest.q_rf_gnawed_field.complete': ['那钟锤是灰麦村的。它每夜都在敲——原来是在叫它们开饭。',
    "That clapper is from Ashwheat's bell. It rang every night. It was calling them to supper."],
  'data.quest.q_rf_ashwheat.name': ['灰麦村', 'Ashwheat'],
  'data.quest.q_rf_ashwheat.desc': ['灰麦村有灯火，可村里不该还有人。去看看，再循着车辙找到领走村民的人。',
    'There are lights in Ashwheat, and no one should be left there. Go and look, then follow the wagon ruts to whoever led the villagers away.'],
  'data.quest.q_rf_ashwheat.offer': ['斥候说灰麦村有火光。灰麦村不该还有人。去看看是谁点的灯，再看看村里的人，被领去了哪儿。',
    "Scouts saw lights in Ashwheat. There shouldn't be anyone left there. Go and see who lit them, and where the villagers were led."],
  'data.quest.q_rf_ashwheat.progress': ['灰麦村……你到了就知道了。', "Ashwheat... you'll understand when you get there."],
  'data.quest.q_rf_ashwheat.complete': ['桥是我烧的。他们在对岸喊，我听见了。我还是烧了。',
    'I burned the bridge. They were calling from the far bank. I heard them. I burned it anyway.'],
  'data.quest.q_rf_marshal.name': ['不眠的元帅', 'The Sleepless Marshal'],
  'data.quest.q_rf_marshal.desc': ['瓦德拉斯元帅还守在渊裂边上，执行他最后的军令。去告诉他，仗打完了。',
    'Lord-Marshal Valdras still holds the edge of the Breach, carrying out his last order. Go and tell him the war is over.'],
  'data.quest.q_rf_marshal.offer': ['我下令撤退，带回两百人。他下令死守，死了三千。他还守在裂口边上。去告诉他，仗打完了。',
    "I ordered the retreat and brought back two hundred. He ordered us to hold, and three thousand died. He's still holding, at the edge of the Breach. Go and tell him the war is over."],
  'data.quest.q_rf_marshal.progress': ['他不会退。你也别退。', "He won't fall back. Don't you either."],
  'data.quest.q_rf_marshal.complete': ['他问是谁下的令？……你该告诉他，是我。',
    'He asked who gave the order? ...You should have told him. It was me.'],
  'data.quest.q_rf_last_toll.name': ['最后的钟声', 'The Last Toll'],
  'data.quest.q_rf_last_toll.desc': ['元帅倒了，赤幡原上的死人今夜都会走向丧钟堡。守住埋骨门，直到天亮。',
    'The Marshal is down. Tonight every dead man on the Red Field walks toward Knellwatch. Hold the Boneyard Gate until dawn.'],
  'data.quest.q_rf_last_toll.offer': ['元帅倒了，裂口在喘。今夜，赤幡原上的死人都会朝这边走。去埋骨门，守到天亮。',
    'The Marshal is down and the Breach is gasping. Tonight every dead man on the Red Field walks this way. Go to the Boneyard Gate and hold it till dawn.'],
  'data.quest.q_rf_last_toll.progress': ['门还在？那就再守一会儿。天快亮了。',
    "The gate still stands? Then hold a little longer. It's nearly dawn."],
  'data.quest.q_rf_last_toll.complete': ['天亮了，钟还挂着。……东边的路，该有人去走了。',
    'Dawn, and the bell still hangs. ...Someone should take the east road now.'],
  'data.quest.q_rf_black_blood.name': ['黑血', 'Black Blood'],
  'data.quest.q_rf_black_blood.desc': ['玛勒要六团还温着的渊血。从渗血洼的凝块里取，别用手碰，送去她的救护站。',
    'Marl needs six clots of breach-blood, still warm. Take them from the clots in the Seep, never bare-handed, and bring them to her dressing station.'],
  'data.quest.q_rf_black_blood.offer': ['玛勒在城外的救护站。沾了渊血的伤员会变灰，然后不再喊疼。她要六团还温着的血块。',
    'Marl keeps a dressing station outside the walls. The wounded who touch breach-blood turn grey and stop crying out. She needs six clots, still warm.'],
  'data.quest.q_rf_black_blood.progress': ['别用手碰。玛勒会教你。', "Don't touch it bare-handed. Marl will show you."],
  // The Captain turns S1 in, so the turn-in line is hers; Marl's discovery (chapter1.md §6 S1 "complete (Marl)") waits
  // for K6 as her quest-gated line (./ch1Npcs.ts data.npc.plains_herbalist.after.q_rf_black_blood).
  'data.quest.q_rf_black_blood.complete': ['玛勒说，血里有声音。……别问我是谁的。',
    "Marl says the blood has voices in it. ...Don't ask me whose."],
  // 2F review: the name of S1's permanent reward (chapter1.md §6 S1: +15 max life), the line or toast UE shows on its
  // EvPermanentReward (`data.quest.<questId>.permanent`, optional: a quest without one shows the generic reward text).
  'data.quest.q_rf_black_blood.permanent': ['玛勒的苦药', "Marl's Bitter Draught"],
  'data.quest.q_rf_barrowmoss.name': ['苦冢苔', 'Barrowmoss'],
  'data.quest.q_rf_barrowmoss.desc': ['旧礼说，坟上烧苦冢苔，死人睡得沉些。去埋骨壕边采五把，连根拔。',
    'The old rite says barrowmoss burned over a grave makes the dead sleep deeper. Pull five handfuls by the trenches, roots and all.'],
  'data.quest.q_rf_barrowmoss.offer': ['旧礼说：在坟上烧苦冢苔，死人就睡得沉些。埋骨壕边长着一些。采五把来——在他们醒来之前。',
    'The old rite says: burn barrowmoss over a grave and the dead sleep deeper. Some grows by the trenches. Bring five handfuls, before they wake.'],
  'data.quest.q_rf_barrowmoss.progress': ['苔要连根拔。根里有灰，灰才压得住。',
    'Pull it by the root. The ash is in the root; the ash is what holds them down.'],
  'data.quest.q_rf_barrowmoss.complete': ['闻到了吗？像雨后的灰。今晚，他们会睡得安稳些。',
    "Smell that? Like ash after rain. Tonight they'll sleep a little better."],
  'data.quest.q_rf_tag_thief.name': ['名牌窃贼', 'The Tag-Thief'],
  'data.quest.q_rf_tag_thief.desc': ['有人在割死人颈上的名牌。顺着痕迹找到他，把名牌拿回来。',
    'Someone is cutting the name-tags off the dead. Follow his trail and bring the tags back.'],
  'data.quest.q_rf_tag_thief.offer': ['有人在割死人脖子上的名牌。没有名牌，钟就不知道该为谁敲。找到他。',
    "Someone is cutting the name-tags off the dead. Without a tag, the bell doesn't know whom it tolls for. Find him."],
  'data.quest.q_rf_tag_thief.progress': ['一块名牌，一个名字。少一块，就少敲一下。',
    'One tag, one name. One tag missing, one toll missing.'],
  'data.quest.q_rf_tag_thief.complete': ['四十一个名字。哈尔德的小儿子也在里面。……银子，你自己拿主意。',
    "Forty-one names. Hald's youngest is among them. ...The silver is yours to decide."],
  'data.quest.q_rf_oathless.name': ['悬赏：断誓者哈克', 'Bounty: Harke the Oathless'],
  'data.quest.q_rf_oathless.desc': ['柯兰的老军士哈克把朝圣者卖给赤誓会。柯兰要他的人头，拿去换丧钟堡的门。',
    "Corran's old sergeant Harke sells pilgrims to the Red-Oath. Corran wants his head, as the price of Knellwatch's gate."],
  'data.quest.q_rf_oathless.offer': ['哈克是我的老军士，他把抓来的朝圣者卖给赤誓会。我要他的人头——拿它换丧钟堡的门。',
    "Harke was my sergeant. He sells captured pilgrims to the Red-Oath. I want his head. It's my price for Knellwatch's gate."],
  'data.quest.q_rf_oathless.progress': ['他在逃兵洼。他认得我的脸，不认得你的。',
    "He's in Deserters' Hollow. He knows my face. He doesn't know yours."],
  'data.quest.q_rf_oathless.complete': ['头给我，还是给队长？……你定。我认了。',
    "The head to me, or to the Captain? ...You choose. I'll live with it."],
  'data.quest.q_rf_lanternwisp.name': ['灯魂', 'The Lanternwisp'],
  'data.quest.q_rf_lanternwisp.desc': ['每夜有一点灯光在泣沟的坟间走。跟着它，看它最后停在哪儿。',
    'Each night a light walks among the graves of the Weeping Ditch. Follow it and see where it stops.'],
  'data.quest.q_rf_lanternwisp.offer': ['孩子们说，每夜有一点灯光在泣沟一带走，从一座坟走到另一座。去看看它最后停在哪儿。别跟错了灯。',
    "The children say a light walks the Weeping Ditch each night, from grave to grave. See where it stops. Don't follow the wrong light."],
  'data.quest.q_rf_lanternwisp.progress': ['真灯是暖的。冷的那些，别伸手。',
    'The true one is warm. The cold ones, keep your hands off.'],
  // The lantern itself lies dark in the trench where the seventh man dropped it (M1, lore_rf_echo_01); what walks the
  // Weeping Ditch is its light, Pell's (story-bible.md §8-9).
  'data.quest.q_rf_lanternwisp.complete': ['是佩尔的灯火。收尸队里最小的那个，灯是他提的。它愿意跟你，就带它走吧。',
    "That's Pell's light. The youngest of the burial detail; he carried the lantern. If it wants to follow you, take it."],
  'data.quest.q_rf_hallowed_ground.name': ['最后的圣地', 'Hallowed Ground'],
  'data.quest.q_rf_hallowed_ground.desc': ['掘墓人伯恩推着一车有名字的死人去最后的圣地。天黑前入了土，他们才不会自己走。护着他。',
    "Old Bern is pushing a cart of named dead to the last hallowed ground. Only in the earth by nightfall will they stay down. Guard him."],
  'data.quest.q_rf_hallowed_ground.offer': ['伯恩要把车上的人送进南边的圣地。天黑前入不了土，他们就会自己走路。护着他。',
    "Bern is taking a cart of the dead to the hallowed ground in the south. If they're not in the earth by nightfall, they'll walk on their own. Guard him."],
  'data.quest.q_rf_hallowed_ground.progress': ['车轮响一下，就是一个名字。', 'Every turn of the wheel is a name.'],
  'data.quest.q_rf_hallowed_ground.complete': ['圣地还肯收他们。……也许是最后一次了。',
    'The ground still takes them. ...Perhaps for the last time.'],
  // S7 (Wave 3, package 3B; chapter1.md §6 S7): the Pit of the Faithful. Its turn-in line is the Flame Niche's beat:
  // what the hero found at the bottom, said back to them by Aldwin.
  'data.quest.q_rf_the_pit.name': ['信者之坑', 'The Pit of the Faithful'],
  // 3B review: the log says what the offer says ("something is digging": the objective row names him once he is the
  // target) and the two languages say the same thing (放倒 = bring down).
  'data.quest.q_rf_the_pit.desc': ['焚尸坑底下还有一层，有东西在下面挖。下去，放倒那个挖坑的，让坑底的死人躺下，再看看坑底留着什么。',
    'There is another floor under the burn pit, and something is digging down there. Go down, bring the digger down, let the dead at the bottom lie down, and see what is left at the very bottom.'],
  'data.quest.q_rf_the_pit.offer': ['你醒来的那个坑，底下还有一层。火熄了，可坑底有东西在挖。下去看看——那是你的来处。',
    "The pit you woke in has another floor beneath it. The fire's out, but something down there is digging. Go and look. That's where you came from."],
  'data.quest.q_rf_the_pit.progress': ['坑底不见天。带着你掌心的光。', "There's no sky down there. Take the light in your palm."],
  'data.quest.q_rf_the_pit.complete': ['坑底的石龛空了，五道焦痕围着它。……那团火，在下面等了你一千年。',
    'The niche at the bottom is empty, with five burn marks round it. ...That fire waited a thousand years for you down there.'],
  // The name of S7's permanent reward (chapter1.md §6 S7: +1 skill point, once per difficulty).
  'data.quest.q_rf_the_pit.permanent': ['空龛余温', "The Empty Niche's Warmth"],

  // ── Objective targets the roster strings (ch1World.ts) do not already name (getQuestTargetName:
  // `data.questTarget.<targetId>`); `plains_herbalist` is S1's delivery ──
  'data.questTarget.zone_rf_ashwheat': ['灰麦村', 'Ashwheat'],
  // S7's last objective (3B review): the Flame Niche, named as the hero knows it before seeing it.
  'data.questTarget.zone_rf_flame_niche': ['坑底的石龛', 'The niche at the bottom'],
  'data.questTarget.miniboss_corpseherd': ['尸牧婆', 'The Corpseherd'],
  'data.questTarget.mat_breach_ichor': ['渊血样本', 'Breach-Blood Sample'],
  'data.questTarget.plains_herbalist': ['把血样交给玛勒', 'Bring the samples to Marl'],
  'data.questTarget.mat_barrowmoss': ['苦冢苔', 'Barrowmoss'],
  'data.questTarget.clue_rf_tag_cord': ['无名的死人', 'A Nameless Body'],
  'data.questTarget.clue_rf_tag_cloth': ['铁蒺藜', 'The Caltrops'],
  'data.questTarget.clue_rf_tag_ashes': ['余火', 'The Banked Fire'],
  'data.questTarget.mat_tag_pouch': ['名牌袋', 'Pouch of Name-Tags'],
  'data.questTarget.clue_rf_lantern_1': ['燃着残烛的坟', 'Grave with a Candle Stub'],
  'data.questTarget.clue_rf_lantern_2': ['冷灯边的坟', 'Grave by the Cold Lights'],
  'data.questTarget.clue_rf_lantern_3': ['描过名字的坟', 'Grave with a Retraced Name'],
  'data.questTarget.clue_rf_lantern_4': ['灯停下的坟', 'Where the Light Stopped'],
  'data.questTarget.escort_rf_bern': ['护送伯恩去最后的圣地', 'Escort Bern to the hallowed ground'],
  // S7: the Pitwarden, and the Pit itself (the clear_area objective's target).
  'data.questTarget.sub_pitwarden': ['掘坑官', 'The Pitwarden'],
  'data.questTarget.sub_rf_pit': ['信者之坑', 'The Pit of the Faithful'],

  // ── Clue notes (a clue floats "<target>\n<note>", quests 3.5): the Tag-Thief's trail (chapter1.md S3) and the
  // Lanternwisp's graves (S5) ──
  'data.questClue.clue_rf_tag_cord': ['一根割断的名牌绳，切口很新。', 'A cut tag-cord. The cut is fresh.'],
  'data.questClue.clue_rf_tag_cloth': ['铁蒺藜上挂着一片圣战军的罩袍。', 'A scrap of crusade tabard on the caltrops.'],
  'data.questClue.clue_rf_tag_ashes': ['一堆余火，灰里有熔化的银。', 'A banked fire. Melted silver in the ash.'],
  'data.questClue.clue_rf_lantern_1': ['坟头一截蜡烛还温着。灯油一滴一滴，往东去了。',
    'A candle stub on the grave, still warm. Lamp oil drips away east.'],
  'data.questClue.clue_rf_lantern_2': ['沟里晃着几点冷光。这座坟前的那盏，是暖的。',
    'Cold lights sway in the ditch. The one at this grave is warm.'],
  'data.questClue.clue_rf_lantern_3': ['墓牌上的名字，有人用灰重新描了一遍。',
    'Someone has traced the name on the marker again, in ash.'],
  'data.questClue.clue_rf_lantern_4': ['灯停在这座坟前，不走了。像是在等人。',
    'The light stops at this grave and goes no further. As if it were waiting for someone.'],

  // ── Labelled reward choices (K1 `rewards.choiceLabels`, one per `choices` slot): the moral choices of S3 and S4 ──
  'data.questChoice.q_rf_tag_thief.jewelry': ['留下熔银', 'Keep the melted silver'],
  'data.questChoice.q_rf_tag_thief.weapon': ['交给哈尔德', 'Give it to Hald'],
  'data.questChoice.q_rf_oathless.weapon': ['人头给柯兰', 'The head to Corran'],
  'data.questChoice.q_rf_oathless.offhand': ['人头给队长', 'The head to the Captain'],

  // ── The escort and the defend target (QuestWorld Q11: data.escortNpc / data.defendTarget.<quest id without q_>) ──
  'data.escortNpc.rf_hallowed_ground': ['掘墓人伯恩', 'Old Bern'],
  'data.defendTarget.rf_last_toll': ['埋骨门', 'The Boneyard Gate'],
};
