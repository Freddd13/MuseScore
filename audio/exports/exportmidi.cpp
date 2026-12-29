#include <QJsonDocument>
#include <QRegularExpression>
#include "libmscore/textbase.h"
#include "libmscore/playbacktiming.h"
//=============================================================================
//  MuseScore
//  Music Composition & Notation
//
//  Copyright (C) 2002-2011 Werner Schweer
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License version 2
//  as published by the Free Software Foundation and appearing in
//  the file LICENCE.GPL
//=============================================================================

#include "exportmidi.h"
#include "libmscore/rendermidi.h"

#include "audio/midi/midifile.h"
#include "audio/midi/event.h"

#include "libmscore/chordrest.h"
#include "libmscore/chord.h"
#include "libmscore/note.h"
#include "libmscore/symbol.h"
#include "libmscore/handbracket.h"
#include "libmscore/fingering.h"
#include "libmscore/pianofingering.h"
#include "libmscore/key.h"
#include "libmscore/lyrics.h"
#include "libmscore/measure.h"
#include "libmscore/segment.h"
#include "libmscore/part.h"
#include "libmscore/rehearsalmark.h"
#include "libmscore/repeatlist.h"
#include "libmscore/repeatexpansion.h"
#include "libmscore/score.h"
#include "libmscore/sig.h"
#include "libmscore/staff.h"
#include "libmscore/synthesizerstate.h"
#include "libmscore/tempo.h"
#include "libmscore/tie.h"

#include "mscore/preferences.h"

namespace Ms {
#include "midihandannotations.inc"
QVector<MidiGateNote> prepareMidiPostprocess(const MidiGateData& input,const MidiExportOptions& options,const std::function<bool()>& canceled) {
      auto data=input;for(auto& n:data.notes)if(options.handOverrides.contains(n.id))n.hand=options.handOverrides[n.id];
      MidiGateProcessor processor;QVector<MidiGateNote> rows;
      if(options.crop)rows=processor.process(data,options.gate,canceled);else rows=data.notes;
      if(options.splitHands)return assignMidiHands(data,rows,options,canceled);
      return rows;
      }

//---------------------------------------------------------
//   writeHeader
//---------------------------------------------------------

void ExportMidi::writeHeader(MidiTrack& tempoTrack)
      {
      if (mf.tracks().isEmpty())
            return;
#if 0 // TODO
      MeasureBase* measure  = cs->first();

      foreach (const Element* e, *measure->el()) {
            if (e->type() == Element::TEXT) {
                  const Text* text = (const Text*)(e);
                  QString str = text->getText();
                  int len     = str.length() + 1;
                  unsigned char* data = new unsigned char[len];
                  strcpy((char*)(data), str.toLatin1().data());
                  Event ev(ME_META);
                  ev.setOntime(0);
                  ev.setData(data);
                  ev.setLen(len);

                  switch (text->subtype()) {
                        case TEXT_TITLE:
                              ev.setMetaType(META_TITLE);
                              track.insert(ev);
                              break;
                        case TEXT_SUBTITLE:
                              ev.setMetaType(META_SUBTITLE);
                              track.insert(ev);
                              break;
                        case TEXT_COMPOSER:
                              ev.setMetaType(META_COMPOSER);
                              track.insert(ev);
                              break;
                        case TEXT_TRANSLATOR:
                              ev.setMetaType(META_TRANSLATOR);
                              track.insert(ev);
                              break;
                        case TEXT_POET:
                              ev.setMetaType(META_POET);
                              track.insert(ev);
                              break;
                        default:
                              break;
                        }
                  }
            }
#endif

      //--------------------------------------------
      //    write track names
      //--------------------------------------------

      int staffIdx = 0;
      for (auto& track: mf.tracks()) {
            Staff* staff  = cs->staff(staffIdx);

            QByteArray partName = staff->partName().toUtf8();
            int len = partName.length() + 1;
            std::vector<unsigned char> data(partName.constData(), partName.constData() + len);

            MidiEvent ev;
            ev.setType(ME_META);
            ev.setMetaType(META_TRACK_NAME);
            ev.setEData(std::move(data));
            ev.setLen(len);

            track.insert(0, ev);


            ++staffIdx;
            }


      //--------------------------------------------
      //    write time signature
      //--------------------------------------------

      TimeSigMap* sigmap = cs->sigmap();
      for (const RepeatSegment* rs : cs->repeatList()) {
            int startTick  = rs->tick;
            int endTick    = startTick + rs->len();
            int tickOffset = rs->utick - rs->tick;

            auto bs = sigmap->lower_bound(startTick);
            auto es = sigmap->lower_bound(endTick);

            for (auto is = bs; is != es; ++is) {
                  SigEvent se = is->second;
                  Fraction ts(se.timesig());
                  int n;
                  switch (ts.denominator()) {
                        case 1:  n = 0; break;
                        case 2:  n = 1; break;
                        case 4:  n = 2; break;
                        case 8:  n = 3; break;
                        case 16: n = 4; break;
                        case 32: n = 5; break;
                        default:
                              n = 2;
                              qDebug("ExportMidi: unknown time signature %s",
                                 qPrintable(ts.print()));
                              break;
                        }

                  MidiEvent ev;
                  ev.setType(ME_META);
                  ev.setMetaType(META_TIME_SIGNATURE);
                  ev.setLen(4);
                  ev.setEData({ static_cast<unsigned char>(ts.numerator()),
                                static_cast<unsigned char>(n),
                                24,
                                8 });
                  tempoTrack.insert(pauseMap.addPauseTicks(is->first + tickOffset), ev);
                  }
            }

      //---------------------------------------------------
      //    write key signatures
      //    assume every staff corresponds to a midi track
      //---------------------------------------------------

      staffIdx = 0;
      for (auto& track: mf.tracks()) {
            Staff* staff  = cs->staff(staffIdx);
            KeyList* keys = staff->keyList();

            bool initialKeySigFound = false;
            for (const RepeatSegment* rs : cs->repeatList()) {
                  int startTick  = rs->tick;
                  int endTick    = startTick + rs->len();
                  int tickOffset = rs->utick - rs->tick;

                  auto sk = keys->lower_bound(startTick);
                  auto ek = keys->lower_bound(endTick);

                  for (auto ik = sk; ik != ek; ++ik) {
                        MidiEvent ev;
                        ev.setType(ME_META);
                        Key key       = ik->second.key();   // -7 -- +7
                        ev.setMetaType(META_KEY_SIGNATURE);
                        ev.setLen(2);
                        ev.setEData({ static_cast<unsigned char>(key), 0 /* major */ });
                        int tick = ik->first + tickOffset;
                        track.insert(pauseMap.addPauseTicks(tick), ev);
                        if (tick == 0)
                              initialKeySigFound = true;
                        }
                  }

            // fall back write a default C keysig if no initial keysig found
            if (!initialKeySigFound) {
                  MidiEvent ev;
                  ev.setType(ME_META);
                  ev.setMetaType(META_KEY_SIGNATURE);
                  ev.setLen(2);
                  ev.setEData({ 0 /* key */, 0 /* major */ });
                  track.insert(0, ev);
                  }

            ++staffIdx;
            }

      //--------------------------------------------
      //    write tempo changes from PauseMap
      //     don't need to unwind or add pauses as this was done already
      //--------------------------------------------

      TempoMap* tempomap = pauseMap.tempomapWithPauses;
      qreal relTempo = tempomap->relTempo();
      for (auto it = tempomap->cbegin(); it != tempomap->cend(); ++it) {
            MidiEvent ev;
            ev.setType(ME_META);
            //
            // compute midi tempo: microseconds / quarter note
            //
            int tempo = (int)lrint((1.0 / (it->second.tempo * relTempo)) * 1000000.0);

            ev.setMetaType(META_TEMPO);
            ev.setLen(3);
            ev.setEData({ static_cast<unsigned char>(tempo >> 16),
                          static_cast<unsigned char>(tempo >> 8),
                          static_cast<unsigned char>(tempo) });
            tempoTrack.insert(it->first, ev);
            }
      }

//---------------------------------------------------------
//  write
//    export midi file
//    return false on error
//
//    The 3rd and 4th versions of write create a temporary, uninitialized synth state
//    so we can render the midi - it should fall back correctly to the defaults, with a warning.
//    These should only be used for tests. When actually rendering midi as a user action,
//    make sure to use the 1st and 2nd versions, passing the global musescore synth state
//    from mscore->synthesizerState() as the synthState parameter.
//---------------------------------------------------------

bool ExportMidi::write(QIODevice* device, bool midiExpandRepeats, bool exportRPNs, const SynthesizerState& synthState)
      { return write(device, midiExpandRepeats, exportRPNs, synthState, MidiExportOptions()); }

bool ExportMidi::write(QIODevice* device, bool midiExpandRepeats, bool exportRPNs, const SynthesizerState& synthState, const MidiExportOptions& options)
      { return writeAdapted(device,midiExpandRepeats,exportRPNs,synthState,options,{}); }

bool ExportMidi::writeAdapted(QIODevice* device,bool midiExpandRepeats,bool exportRPNs,const SynthesizerState& synthState,
                              const MidiExportOptions& options,const std::function<void(EventMap&)>& adapt)
      {
      RepeatExpansionScope repeatPolicy(cs->masterScore(),midiExpandRepeats);
      QVector<MidiGateSource> sources;
      QHash<const Note*,QString> handSources;
      const auto handAssignments=(collectGateData || options.crop || options.splitHands)?exportWrittenHands(cs,handSources):QHash<const Note*,int>{};
      QHash<const Note*,QVector<MidiGateInstruction>> tiedInstructions;
      auto readFingers=[](const Note* note,MidiGateInstruction& point) {
            QVector<int> sequence;
            for(auto e:note->el())if(e->isFingering()) {
                  const auto text=toFingering(e)->plainText();point.fingerings.append(text);
                  point.fingeringSet=true;
                  const auto steps=PianoFingering::substitution(text);
                  if(!steps.isEmpty()){if(!sequence.isEmpty()&&sequence!=steps){point.finger=-1;point.fingerMask=0;}sequence=steps;}
                  const int mask=steps.isEmpty()?PianoFingering::choices(text):1<<(steps.first()-1);if(!mask)continue;
                  if(point.finger<0)continue;
                  if(point.fingerMask && !(point.fingerMask&mask)){point.finger=-1;point.fingerMask=0;}
                  else point.fingerMask=point.fingerMask?point.fingerMask&mask:mask;
                  }
            if(point.finger>=0 && point.fingerMask && !(point.fingerMask&(point.fingerMask-1)))
                  for(int finger=1;finger<=5;++finger)if(point.fingerMask==(1<<(finger-1)))point.finger=finger;
            };
      auto hasHandMark=[](const Note* note) {
            QList<const Symbol*> symbols;
            for(const auto& list:{note->el(),note->chord()->el()})for(auto e:list)if(e->isSymbol())symbols.append(toSymbol(e));
            for(int i=0;i<symbols.size();++i) {
                  if(symbols[i]->handEligible())return true;
                  for(auto e:symbols[i]->leafs())if(e->isSymbol())symbols.append(toSymbol(e));
                  }
            return false;
            };
      auto writtenInstructions=[&](const Note* origin) {
            auto cached=tiedInstructions.constFind(origin);if(cached!=tiedInstructions.cend())return cached.value();
            QVector<MidiGateInstruction> result;QSet<const Note*> visited;
            auto current=origin;int previousHand=handAssignments.value(origin,-1);
            while(current && !visited.contains(current)) {
                  visited.insert(current);
                  if(current!=origin) {
                        MidiGateInstruction point;point.sourceTick=current->chord()->tick().ticks();
                        const auto measure=current->chord()->measure();point.measure=measure->no()+1;point.beat=1.+double(point.sourceTick-measure->tick().ticks())/(DIVISION*4./measure->timesig().denominator());
                        const int hand=handAssignments.value(current,-1);
                        point.handSet=hasHandMark(current) || hand!=-1&&hand!=previousHand;
                        point.hand=hand;readFingers(current,point);
                        if(point.handSet)previousHand=hand;
                        if(point.handSet || !point.fingerings.isEmpty())result.append(point);
                        }
                  current=current->tieFor()?current->tieFor()->endNote():nullptr;
                  }
            tiedInstructions.insert(origin,result);return result;
            };
      mf.tracks().clear();
      mf.setDivision(DIVISION);
      mf.setFormat(1);
      QList<MidiTrack>& tracks = mf.tracks();
      MidiTrack tempoTrack;
      tempoTrack.setOutChannel(0);

      for (int i = 0; i < cs->nstaves(); ++i)
            tracks.append(MidiTrack());

      EventMap events;
      if (options.writtenPedal) {
            auto master = cs->masterScore(); const bool previous = master->expandRepeats();
            master->setExpandRepeats(midiExpandRepeats);
            MidiRenderer::Context context(synthState); context.metronome = false;
            context.renderHarmony = true; context.pedalPlayback = false;
            MidiRenderer(cs).renderScore(&events, context);
            master->setExpandRepeats(previous);
            }
      else cs->renderMidi(&events, false, midiExpandRepeats, synthState);

      if (adapt) adapt(events);
      const int preRoll = PlaybackTiming::exportOffset(events);
      pauseMap.calculate(cs);
      writeHeader(tempoTrack);
      if (preRoll) {
            // Initial setup precedes anticipated notes. Later tempo, meter and key
            // changes stay attached to their score positions.
            auto shiftHeader = [preRoll](MidiTrack& track) {
                  std::multimap<int, MidiEvent> shifted;
                  for (const auto& event : track.events())
                        shifted.emplace(event.first == 0 ? 0 : event.first + preRoll, event.second);
                  track.events().swap(shifted);
                  };
            shiftHeader(tempoTrack);
            for (auto& track : tracks) shiftHeader(track);
            }
      struct GatePass {int start,end,writtenEnd;};QVector<GatePass> gatePasses;
      if(collectGateData || options.crop || options.splitHands)for(auto pass:cs->repeatList())
            gatePasses.append({pass->utick,pass->utick+pass->len(),pass->tick+pass->len()});

      int staffIdx = 0;
      for (auto &track: tracks) {
            Staff* staff = cs->staff(staffIdx);
            Part* part   = staff->part();

            track.setOutPort(part->midiPort());
            track.setOutChannel(part->midiChannel());

            // Pass through the all instruments in the part
            const InstrumentList* il = part->instruments();
            for (auto j = il->begin(); j!= il->end(); j++) {
                  // Pass through the all channels of the instrument
                  // "normal", "pizzicato", "tremolo" for Strings,
                  // "normal", "mute" for Trumpet
                  for (const Channel* instrChan : j->second->channel()) {
                        const Channel* ch = part->masterScore()->playbackChannel(instrChan);
                        char port    = part->masterScore()->midiPort(ch->channel());
                        char channel = part->masterScore()->midiChannel(ch->channel());

                        int exportedProgram=ch->program(),exportedBank=ch->bank();
                        const bool vst=ch->synti()=="KumoVST";
                        if(vst) {
                              const auto group=cs->masterScore()->synthesizerState().group("KumoVST");
                              for(const auto& value:group)if(value.id==0) {
                                    const auto config=QJsonDocument::fromJson(value.data.toUtf8()).toVariant().toMap();
                                    for(const auto& v:config["slots"].toList())if(v.toMap()["id"].toInt()==ch->bank()) {
                                          const auto original=v.toMap()["originalPatch"].toMap();
                                          exportedProgram=original["program"].toInt();exportedBank=original["bank"].toInt();
                                          }
                                    }
                              }
                        if (staff->isTop()) {
                              track.insert(0, MidiEvent(ME_CONTROLLER, channel, CTRL_RESET_ALL_CTRL, 0));
                              // We need this to get the correct pitch of bends
                              // Hidden under preferences because some software
                              // crashes when receiving RPNs: https://musescore.org/en/node/37431
                              if (channel != 9 && exportRPNs) {
                                    // set pitch bend sensitivity to 12 semitones:
                                    track.insert(0, MidiEvent(ME_CONTROLLER, channel, CTRL_LRPN, 0));
                                    track.insert(0, MidiEvent(ME_CONTROLLER, channel, CTRL_HRPN, 0));
                                    track.insert(0, MidiEvent(ME_CONTROLLER, channel, CTRL_HDATA, 12));

                                    // reset fine tuning
                                    /*track.insert(0, MidiEvent(ME_CONTROLLER, channel, CTRL_LRPN, 1));
                                    track.insert(0, MidiEvent(ME_CONTROLLER, channel, CTRL_HRPN, 0));
                                    track.insert(0, MidiEvent(ME_CONTROLLER, channel, CTRL_HDATA, 64));*/

                                    // deactivate rpn
                                    track.insert(0, MidiEvent(ME_CONTROLLER, channel, CTRL_LRPN, 127));
                                    track.insert(0, MidiEvent(ME_CONTROLLER, channel, CTRL_HRPN, 127));
                              }

                              if (exportedProgram != -1)
                                    track.insert(0, MidiEvent(ME_CONTROLLER, channel, CTRL_PROGRAM, exportedProgram));
                              track.insert(0, MidiEvent(ME_CONTROLLER, channel, CTRL_VOLUME, ch->volume()));
                              track.insert(0, MidiEvent(ME_CONTROLLER, channel, CTRL_PANPOT, ch->pan()));
                              track.insert(0, MidiEvent(ME_CONTROLLER, channel, CTRL_REVERB_SEND, ch->reverb()));
                              track.insert(0, MidiEvent(ME_CONTROLLER, channel, CTRL_CHORUS_SEND, ch->chorus()));
                              }

                        // Export port to MIDI META event
                        if (track.outPort() >= 0 && track.outPort() <= 127) {
                              MidiEvent ev;
                              ev.setType(ME_META);
                              ev.setMetaType(META_PORT_CHANGE);
                              ev.setLen(1);
                              ev.setEData({ static_cast<unsigned char>(track.outPort()) });
                              track.insert(0, ev);
                              }

                        for (auto i = events.begin(); i != events.end(); ++i) {
                              const NPlayEvent& event = i->second;

                              if (event.isMuted())
                                    continue;
                              if (event.discard() == staffIdx + 1 && event.velo() > 0)
                                    // turn note off so we can restrike it in another track
                                    track.insert(preRoll + pauseMap.addPauseTicks(i->first), MidiEvent(ME_NOTEON, channel,
                                                                     event.pitch(), 0));

                              if (event.getOriginatingStaff() != staffIdx)
                                    continue;

                              if (event.discard() && event.velo() == 0)
                                    // ignore noteoff but restrike noteon
                                    continue;

                              if (!exportRPNs && event.type() == ME_CONTROLLER && event.portamento())
                                    // ignore portamento control events if exportRPN isn't switched on
                                    continue;

                              char eventPort    = cs->masterScore()->midiPort(event.channel());
                              char eventChannel = cs->masterScore()->midiChannel(event.channel());
                              if (port != eventPort || channel != eventChannel)
                                    continue;

                              if (event.type() == ME_NOTEON) {
                                    if ((collectGateData || options.crop || options.splitHands) && event.velo() > 0) {
                                          const Note* note = event.noteEventOwner() ? event.noteEventOwner() : event.note();
                                          if (note) {
                                                MidiGateSource tag;
                                                tag.track = staffIdx + 1;
                                                tag.on = pauseMap.addPauseTicks(i->first);
                                                tag.pitch = (!exportRPNs && event.portamento()) ? event.note()->pitch() : event.pitch();
                                                tag.channel = channel; tag.staff = staffIdx; tag.voice = staffIdx*VOICES+note->voice();
                                                tag.sourceTick = note->chord()->tick().ticks();
                                                tag.sourceUtick = i->first;
                                                tag.sourceMeasure = note->chord()->measure()->no()+1;
                                                int highest = note->ppitch();
                                                auto onset = note->chord()->segment();
                                                for(int t=part->startTrack();t<part->endTrack();++t) {
                                                      auto element=onset->element(t);if(!element||!element->isChord())continue;
                                                      for(auto candidate:toChord(element)->notes())if(!candidate->tieBack())highest=qMax(highest,candidate->ppitch());
                                                      }
                                                tag.partId=part->startTrack();tag.handHint=staffIdx==part->startTrack()/VOICES?1:0;
                                                tag.hand=handAssignments.value(note,-1);tag.handSource=handSources.value(note);tag.displayStaff=note->chord()->vStaffIdx();
                                                tag.handHint=tag.displayStaff==part->startTrack()/VOICES?1:0;
                                                MidiGateInstruction initial;readFingers(note,initial);tag.finger=initial.finger;tag.fingerMask=initial.fingerMask;tag.fingerings=initial.fingerings;
                                                const int offset=event.nominalTick()-tag.sourceTick;
                                                // A repeat jump ends this written continuation. Later passes
                                                // receive their own mapping and pause compensation.
                                                auto pass=std::upper_bound(gatePasses.cbegin(),gatePasses.cend(),event.nominalTick(),[](int tick,const GatePass& p){return tick<p.start;});
                                                if(pass!=gatePasses.cbegin())--pass;
                                                const int writtenEnd=pass!=gatePasses.cend() && event.nominalTick()>=pass->start && event.nominalTick()<pass->end?pass->writtenEnd:tag.sourceTick;
                                                for(auto point:writtenInstructions(note))if(point.sourceTick<writtenEnd) {
                                                      point.tick=pauseMap.addPauseTicks(point.sourceTick+offset);tag.instructions.append(point);
                                                      }
                                                tag.melody = note->ppitch()>=highest;
                                                tag.partName = part->instrumentName(note->tick());
                                                tag.piano = part->instrumentId(note->tick()).contains("piano", Qt::CaseInsensitive);
                                                tag.manual = note->chord()->playEventType() == PlayEventType::User || event.discard() || event.portamento() || note->chord()->isGrace() || event.pitch()!=note->ppitch() || note->chord()->tremolo();
                                                sources.append(tag);
                                                }
                                          }
                                    // use the note values instead of the event values if portamento is suppressed
                                    if (!exportRPNs && event.portamento())
                                          track.insert(preRoll + pauseMap.addPauseTicks(i->first), MidiEvent(ME_NOTEON, channel,
                                                event.note()->pitch(), event.velo()));
                                    else
                                          track.insert(preRoll + pauseMap.addPauseTicks(i->first), MidiEvent(ME_NOTEON, channel,
                                                event.pitch(), event.velo()));
                                    }
                              else if (event.type() == ME_CONTROLLER) {
                                    track.insert(preRoll + pauseMap.addPauseTicks(i->first), MidiEvent(ME_CONTROLLER, channel,
                                          event.controller(), vst && event.controller()==CTRL_HBANK ? ((exportedBank>>7)&127) : vst && event.controller()==CTRL_LBANK ? (exportedBank&127) : vst && event.controller()==CTRL_PROGRAM ? exportedProgram : event.value()));
                                    }
                              else if(event.type() == ME_PITCHBEND) {
                                    track.insert(preRoll + pauseMap.addPauseTicks(i->first), MidiEvent(ME_PITCHBEND, channel,
                                                                     event.dataA(), event.dataB()));
                                    }
                              else {
                                    qDebug("writeMidi: unknown midi event 0x%02x", event.type());
                                    }
                              }
                        }
                  }

            // Export lyrics and RehearsalMarks as Meta events
            for (const RepeatSegment* rs : cs->repeatList()) {
                  int startTick  = rs->tick;
                  int endTick    = startTick + rs->len();
                  int tickOffset = rs->utick - rs->tick;

                  SegmentType st = SegmentType::ChordRest;
                  for (Segment* seg = rs->firstMeasure()->first(st); seg && seg->tick().ticks() < endTick; seg = seg->next1(st)) {
                        // export lyrics
                        for (int i = staffIdx * VOICES; i < (staffIdx + 1) * VOICES; ++i) {
                              ChordRest* cr = toChordRest(seg->element(i));
                              if (cr) {
                                    for (const auto& lyric : cr->lyrics()) {
                                          QByteArray lyricText = lyric->plainText().toUtf8();
                                          if (preferences.getBool(PREF_IO_MIDI_SPACELYRICS)) {
                                                Lyrics::Syllabic syllabic = lyric->syllabic();
                                                if (syllabic == Lyrics::Syllabic::SINGLE || syllabic == Lyrics::Syllabic::END)
                                                     lyricText.push_back(' ');
                                                }
                                          size_t len = lyricText.size() + 1;
                                          std::vector<unsigned char> data(lyricText.constData(), lyricText.constData() + len);

                                          MidiEvent ev;
                                          ev.setType(ME_META);
                                          ev.setMetaType(META_LYRIC);
                                          ev.setEData(std::move(data));
                                          ev.setLen(static_cast<int>(len));

                                          int tick = cr->tick().ticks() + tickOffset;
                                          track.insert(preRoll + pauseMap.addPauseTicks(tick), ev);
                                          }
                                    }
                              }
                        // export RehearsalMarks only for first track
                        if (staffIdx == 0) {
                              for (Element* e : seg->annotations()) {
                                    if (e->isRehearsalMark()) {
                                          RehearsalMark* r = toRehearsalMark(e);
                                          QByteArray rText = r->plainText().toUtf8();
                                          size_t len = rText.size() + 1;
                                          std::vector<unsigned char> data(rText.constData(), rText.constData() + len);

                                          MidiEvent ev;
                                          ev.setType(ME_META);
                                          ev.setMetaType(META_MARKER);
                                          ev.setEData(std::move(data));
                                          ev.setLen(static_cast<int>(len));

                                          int tick = r->segment()->tick().ticks() + tickOffset;
                                          track.insert(preRoll + pauseMap.addPauseTicks(tick), ev);
                                          }
                                    }
                              }
                        }
                  }
            ++staffIdx;
            }
      tracks.prepend(tempoTrack);
      if (preRoll) {
            MidiEvent marker;
            marker.setType(ME_META);
            marker.setMetaType(META_MARKER);
            QByteArray text("Kumo: score first beat");
            text.append('\0'); // MidiFile stores text lengths including the terminator.
            marker.setLen(text.size());
            marker.setEData(std::vector<unsigned char>(text.begin(), text.end()));
            tracks.front().insert(preRoll, marker);
            fprintf(stderr, "Kumo MIDI: score first beat offset %d ticks\n", preRoll);
            }
      if (collectGateData || options.crop || options.splitHands) {
            for (auto& source : sources) source.on += preRoll;
            gateData = midiGateSnapshot(mf, sources);
            gateData.writtenPedal = options.writtenPedal;
            gateData.expandRepeats = midiExpandRepeats;
            gateData.exportRPNs = exportRPNs;
            if (options.crop || options.splitHands) {
                  gateBaseline = mf;gateReport=prepareMidiPostprocess(gateData,options);
                  if(options.splitHands)applyMidiHands(mf,gateReport);else applyMidiGate(mf,gateReport);
                  }
            }
      return !mf.write(device);
      }

bool ExportMidi::write(const QString& name, bool midiExpandRepeats, bool exportRPNs, const SynthesizerState& synthState)
      {
      f.setFileName(name);
      if (!f.open(QIODevice::WriteOnly))
            return false;
      return write(&f, midiExpandRepeats, exportRPNs, synthState);
      }

bool ExportMidi::write(QIODevice* device, bool midiExpandRepeats, bool exportRPNs)
      {
      SynthesizerState ss;
      return write(device, midiExpandRepeats, exportRPNs, ss);
      }

bool ExportMidi::write(const QString& name, bool midiExpandRepeats, bool exportRPNs)
      {
      SynthesizerState ss;
      return write(name, midiExpandRepeats, exportRPNs, ss);
      }

//---------------------------------------------------------
//   PauseMap::calculate
//    MIDI files cannot contain pauses so insert extra ticks and tempo changes instead.
//    The PauseMap and new TempoMap are fully unwound to account for pauses on repeats.
//---------------------------------------------------------

void ExportMidi::PauseMap::calculate(const Score* s)
      {
      Q_ASSERT(s);
      TimeSigMap* sigmap = s->sigmap();
      TempoMap* tempomap = s->tempomap();

      this->insert(std::pair<const int, int> (0, 0)); // can't start with a pause

      tempomapWithPauses = new TempoMap();
      tempomapWithPauses->setRelTempo(tempomap->relTempo());

      for (const RepeatSegment* rs : s->repeatList()) {
            int startTick  = rs->tick;
            int endTick    = startTick + rs->len();
            int tickOffset = rs->utick - rs->tick;

            auto se = tempomap->lower_bound(startTick);
            auto ee = tempomap->lower_bound(endTick+1); // +1 to include first tick of next RepeatSegment

            for (auto it = se; it != ee; ++it) {
                  int tick = it->first;
                  int utick = tick + tickOffset;

                  if (qFuzzyIsNull(it->second.pause)) {
                        // We have a regular tempo change. Don't include tempo change from first tick of next RepeatSegment (it will be included later).
                        if (tick != endTick)
                              tempomapWithPauses->insert(std::pair<const int, TEvent> (this->addPauseTicks(utick), it->second));
                        }
                  else {
                        // We have a pause event. Don't include pauses from first tick of current RepeatSegment (it was included in the previous one).
                        if (tick != startTick) {
                              Fraction timeSig(sigmap->timesig(tick).timesig());
                              qreal quarterNotesPerMeasure = (4.0 * timeSig.numerator()) / timeSig.denominator();
                              int ticksPerMeasure =  quarterNotesPerMeasure * DIVISION; // store a full measure of ticks to keep barlines in same places
                              tempomapWithPauses->setTempo(this->addPauseTicks(utick), quarterNotesPerMeasure / it->second.pause); // new tempo for pause
                              this->insert(std::pair<const int, int> (utick, ticksPerMeasure + this->offsetAtUTick(utick))); // store running total of extra ticks
                              tempomapWithPauses->setTempo(this->addPauseTicks(utick), it->second.tempo); // restore previous tempo
                              }
                        }
                  }
            if (!qFuzzyIsNull(rs->pause)) {
                  int utick = rs->utick + rs->len();

                  Fraction timeSig(sigmap->timesig(endTick).timesig());
                  qreal quarterNotesPerMeasure = (4.0 * timeSig.numerator()) / timeSig.denominator();
                  int ticksPerMeasure = quarterNotesPerMeasure * DIVISION;

                  tempomapWithPauses->setTempo(this->addPauseTicks(utick), quarterNotesPerMeasure / rs->pause);
                  this->insert(std::pair<const int, int> (utick, ticksPerMeasure + this->offsetAtUTick(utick)));
                  tempomapWithPauses->setTempo(this->addPauseTicks(utick), tempomap->tempo(endTick));
                  }
            }
      }

//---------------------------------------------------------
//   PauseMap::offsetAtUTick
//    In total, how many extra ticks have been inserted prior to this utick.
//---------------------------------------------------------

int ExportMidi::PauseMap::offsetAtUTick(int utick) const
      {
      Q_ASSERT(!this->empty()); // make sure calculate was called
      auto i = upper_bound(utick);
      if (i != begin())
            --i;
      return i->second;
      }

}
