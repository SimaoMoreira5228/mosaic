import MosaicCore.Proofs.MemPath
import MosaicCore.Proofs.Release

namespace MosaicCore

def PlaceHole (c : Config) (σ : AState) (r : Ref) (t : Ty) (nw ctx : Cnt) : Prop :=
  ∀ m' : Mem, (∀ y, 0 < ctx y → m' y = c.mem y) → ∀ w' n', Owns m' t w' n' →
    (∀ y, 0 < ctx y → n' y = 0) →
    ∃ m1, m'.write r w' = some m1 ∧ EnvOK m1 σ c.env (ctx + n')

theorem Mem.read_congr {m m' : Mem} {r : Ref} (h : m r.addr = m' r.addr) :
    m.read r = m'.read r := by
  simp [Mem.read, h]

theorem place_slot {c : Config} {σ : AState} {envC : Cnt} (hE : EnvOK c.mem σ c.env envC)
    (hN : NodupKeys σ) (hle : ∀ y, envC y ≤ 1) :
    ∀ (p : Place) (info : PInfo), analyze σ p = .ok info →
      (∃ i, σ.lookup info.root = some i ∧ i.init = .avail) →
      ∃ r w nw ctx, resolve c [] p = some (r, false) ∧ c.mem.read r = some w ∧
        Owns c.mem info.ty w nw ∧ envC = ctx + nw ∧ 0 < ctx r.addr ∧
        PlaceHole c σ r info.ty nw ctx := by
  intro p
  induction p with
  | var x =>
    intro info h hav
    cases hlk : σ.lookup x with
    | none => simp [analyze, hlk] at h
    | some i =>
      simp only [analyze, hlk] at h
      have h' := Except.ok.inj h
      subst h'
      obtain ⟨i', hi', hinit⟩ := hav
      simp only [hlk, Option.some.injEq] at hi'
      subst hi'
      obtain ⟨a, n, ctx, hel, hv, he, hcl⟩ := hE.replace hN hlk
      obtain ⟨v, hmv, hown⟩ := hv.avail hinit
      refine ⟨⟨a, []⟩, v, n, ctx + Cnt.one a, by simp [resolve, hel], Mem.read_root hmv, hown, ?_,
        by simp, ?_⟩
      · subst he
        exact Cnt.ext fun y => by simp <;> omega
      · intro m' hag w' n' hw hsc
        have han : n a = 0 := by
          have := hle a
          subst he
          simp at this
          omega
        have hm'a : m' a = some v := by rw [hag a (by simp)]; exact hmv
        refine ⟨m'.set a (some w'), Mem.write_root hm'a, ?_⟩
        have hn'a : n' a = 0 := hsc a (by simp)
        have := hcl (m'.set a (some w')) n' (fun b hb => by
          have hb1 : b ≠ a := by
            intro e; subst e
            have := hle b
            subst he
            simp at this
            omega
          simp [hb1]
          exact hag b (by simp; omega)) ⟨w', by simp, by
            simp only [hinit]
            exact Owns.frame hw (fun y hy => by
              have : y ≠ a := fun e => by subst e; omega
              simp [this])⟩
        simpa [Cnt.add_assoc] using this
  | fst q ih =>
    intro info h hav
    cases hq : analyze σ q with
    | error e => simp [analyze, hq, bind, Except.bind] at h
    | ok iq =>
      simp only [analyze, hq, bind, Except.bind] at h
      split at h
      · rename_i l r2 hty
        have h' := Except.ok.inj h
        subst h'
        obtain ⟨rq, wq, nwq, ctxq, hres, hrd, hown, he, hcell, hhole⟩ := ih iq hq hav
        rw [hty] at hown hhole
        cases hown with
        | pair _ _ v1 v2 n1 n2 _ h1 h2 htot =>
          obtain ⟨aq, pq⟩ := rq
          have hb : ∀ y, ctxq y + n1 y + n2 y ≤ 1 := fun y => by
            have := hle y
            rw [he, htot] at this
            simp at this
            omega
          refine ⟨⟨aq, pq ++ [Step.fst]⟩, v1, n1, ctxq + n2, ?_, Mem.read_fst hrd, h1, ?_,
            by simpa using Nat.lt_add_right (n2 aq) hcell, ?_⟩
          · simp [resolve, hres]
          · subst htot he
            exact Cnt.ext fun y => by simp <;> omega
          · intro m' hag w' n' hw hsc
            have hcell' : 0 < ctxq aq := hcell
            have hm'a : m' aq = c.mem aq := hag aq (by simp; omega)
            have hread' : m'.read ⟨aq, pq⟩ = some (.pair v1 v2) := by
              simpa [Mem.read, hm'a] using hrd
            rw [Mem.write_fst hread']
            have h2' : Owns m' r2 v2 n2 :=
              Owns.frame h2 (fun y hy => hag y (by simp; omega))
            obtain ⟨m1, hm1, hE1⟩ := hhole m'
              (fun y hy => hag y (by simp; omega))
              (.pair w' v2) (n' + n2) (Owns.pair _ _ w' v2 n' n2 _ hw h2' rfl)
              (fun y hy => by
                have h1y := hsc y (by simp; omega)
                have := hb y
                simp
                omega)
            refine ⟨m1, hm1, ?_⟩
            have : ctxq + (n' + n2) = ctxq + n2 + n' := Cnt.ext fun y => by simp <;> omega
            rw [this] at hE1
            exact hE1
      · simp at h
  | snd q ih =>
    intro info h hav
    cases hq : analyze σ q with
    | error e => simp [analyze, hq, bind, Except.bind] at h
    | ok iq =>
      simp only [analyze, hq, bind, Except.bind] at h
      split at h
      · rename_i l r2 hty
        have h' := Except.ok.inj h
        subst h'
        obtain ⟨rq, wq, nwq, ctxq, hres, hrd, hown, he, hcell, hhole⟩ := ih iq hq hav
        rw [hty] at hown hhole
        cases hown with
        | pair _ _ v1 v2 n1 n2 _ h1 h2 htot =>
          obtain ⟨aq, pq⟩ := rq
          have hb : ∀ y, ctxq y + n1 y + n2 y ≤ 1 := fun y => by
            have := hle y
            rw [he, htot] at this
            simp at this
            omega
          refine ⟨⟨aq, pq ++ [Step.snd]⟩, v2, n2, ctxq + n1, ?_, Mem.read_snd hrd, h2, ?_,
            by simpa using Nat.lt_add_right (n1 aq) hcell, ?_⟩
          · simp [resolve, hres]
          · subst htot he
            exact Cnt.ext fun y => by simp <;> omega
          · intro m' hag w' n' hw hsc
            have hcell' : 0 < ctxq aq := hcell
            have hm'a : m' aq = c.mem aq := hag aq (by simp; omega)
            have hread' : m'.read ⟨aq, pq⟩ = some (.pair v1 v2) := by
              simpa [Mem.read, hm'a] using hrd
            rw [Mem.write_snd hread']
            have h1' : Owns m' l v1 n1 :=
              Owns.frame h1 (fun y hy => hag y (by simp; omega))
            obtain ⟨m1, hm1, hE1⟩ := hhole m'
              (fun y hy => hag y (by simp; omega))
              (.pair v1 w') (n1 + n') (Owns.pair _ _ v1 w' n1 n' _ h1' hw rfl)
              (fun y hy => by
                have h1y := hsc y (by simp; omega)
                have := hb y
                simp
                omega)
            refine ⟨m1, hm1, ?_⟩
            have : ctxq + (n1 + n') = ctxq + n1 + n' := Cnt.ext fun y => by simp <;> omega
            rw [this] at hE1
            exact hE1
      · simp at h
  | deref q ih =>
    intro info h hav
    cases hq : analyze σ q with
    | error e => simp [analyze, hq, bind, Except.bind] at h
    | ok iq =>
      simp only [analyze, hq, bind, Except.bind] at h
      split at h
      · rename_i t hty
        have h' := Except.ok.inj h
        subst h'
        obtain ⟨rq, wq, nwq, ctxq, hres, hrd, hown, he, hcell, hhole⟩ := ih iq hq hav
        rw [hty] at hown hhole
        cases hown with
        | box b' _ w nin _ hw hin htot =>
          obtain ⟨aq, pq⟩ := rq
          have hb : ∀ y, ctxq y + (Cnt.one b' + nin) y ≤ 1 := fun y => by
            have := hle y
            rw [he, htot] at this
            simpa using this
          have hbq : ctxq b' = 0 := by have := hb b'; simp at this; omega
          have hnb : nin b' = 0 := by have := hb b'; simp at this; omega
          have hbo : ∀ y, y ≠ b' → ctxq y + nin y ≤ 1 := fun y hy => by
            have := hb y
            simp [hy] at this
            omega
          refine ⟨⟨b', []⟩, w, nin, ctxq + Cnt.one b', ?_, Mem.read_root hw, hin, ?_,
            by simp, ?_⟩
          · simp [resolve, hres, conflicts_nil, ensure, hrd]
          · subst htot he
            exact Cnt.ext fun y => by simp <;> omega
          · intro m' hag w' n' hw' hsc
            have hm'b : m' b' = some w := by rw [hag b' (by simp)]; exact hw
            refine ⟨m'.set b' (some w'), Mem.write_root hm'b, ?_⟩
            have hn'b : n' b' = 0 := hsc b' (by simp)
            have hOwns : Owns (m'.set b' (some w')) t w' n' :=
              Owns.frame hw' (fun y hy => by
                have : y ≠ b' := fun e => by subst e; omega
                simp [this])
            have haq : 0 < ctxq aq := hcell
            have hqa : aq ≠ b' := fun e => by subst e; omega
            have hmq : (m'.set b' (some w')) aq = c.mem aq := by
              simp only [Mem.set_apply, hqa, if_false]
              exact hag aq (by simp; omega)
            have hrdq : (m'.set b' (some w')).read ⟨aq, pq⟩ = some (.box b') := by
              rw [Mem.read_congr (r := ⟨aq, pq⟩) hmq]
              exact hrd
            obtain ⟨m1, hm1, hE1⟩ := hhole (m'.set b' (some w'))
              (fun y hy => by
                have hy1 : y ≠ b' := fun e => by subst e; omega
                simp [hy1]
                exact hag y (by simp; omega))
              (.box b') (Cnt.one b' + n')
              (Owns.box b' t w' n' _ (by simp) hOwns rfl)
              (fun y hy => by
                have hy1 : y ≠ b' := fun e => by subst e; omega
                have h1y := hsc y (by simp; omega)
                simp [hy1, h1y])
            rw [Mem.write_self hrdq] at hm1
            have hm1' := Option.some.inj hm1
            subst hm1'
            have : ctxq + (Cnt.one b' + n') = ctxq + Cnt.one b' + n' :=
              Cnt.ext fun y => by simp <;> omega
            rw [this] at hE1
            exact hE1
      · rename_i t hty
        split at h
        · simp [throw, throwThe, MonadExceptOf.throw] at h
        · have h' := Except.ok.inj h
          subst h'
          obtain ⟨rq, wq, nwq, ctxq, hres, hrd, hown, he, hcell, hhole⟩ := ih iq hq hav
          rw [hty] at hown
          cases hown
      · rename_i t hty
        split at h
        · simp [throw, throwThe, MonadExceptOf.throw] at h
        · have h' := Except.ok.inj h
          subst h'
          obtain ⟨rq, wq, nwq, ctxq, hres, hrd, hown, he, hcell, hhole⟩ := ih iq hq hav
          rw [hty] at hown
          cases hown
      · simp at h

end MosaicCore
