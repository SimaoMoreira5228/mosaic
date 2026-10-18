import MosaicCore.Proofs.Ownership

namespace MosaicCore

def Ty.at : Ty → List Step → Option Ty
  | t, [] => some t
  | .pair l _, Step.fst :: path => l.at path
  | .pair _ r, Step.snd :: path => r.at path
  | _, _ => none

theorem Owns.path {m : Mem} :
    ∀ (path : List Step) {t : Ty} {v : Val} {n : Cnt} {t' : Ty},
      Owns m t v n → t.at path = some t' →
      ∃ w nw ctx, v.getAt path = some w ∧ Owns m t' w nw ∧ n = ctx + nw ∧
        ∀ w' n', Owns m t' w' n' → ∃ v', v.setAt path w' = some v' ∧ Owns m t v' (ctx + n')
  | [], t, v, n, t', h, ht => by
    simp [Ty.at] at ht
    subst ht
    exact ⟨v, n, 0, by simp [Val.getAt], h, (Cnt.zero_add n).symm,
      fun w' n' hw => ⟨w', by simp [Val.setAt], by rw [Cnt.zero_add]; exact hw⟩⟩
  | Step.fst :: path, t, v, n, t', h, ht => by
    cases h with
    | pair l r v1 v2 n1 n2 total h1 h2 htot =>
      simp only [Ty.at] at ht
      obtain ⟨w, nw, ctx, hg, hw, hn, hset⟩ := Owns.path path h1 ht
      refine ⟨w, nw, ctx + n2, by simpa [Val.getAt] using hg, hw, ?_, ?_⟩
      · subst htot hn
        exact Cnt.ext fun a => by simp; omega
      · intro w' n' hw'
        obtain ⟨v1', hs, ho⟩ := hset w' n' hw'
        refine ⟨.pair v1' v2, by simp [Val.setAt, hs], ?_⟩
        refine Owns.pair l r v1' v2 _ n2 _ ho h2 ?_
        subst htot
        exact Cnt.ext fun a => by simp; omega
    | unit => simp [Ty.at] at ht
    | int => simp [Ty.at] at ht
    | lin => simp [Ty.at] at ht
    | box => simp [Ty.at] at ht
    | enumLeft _ _ _ _ _ => simp [Ty.at] at ht
    | enumRight _ _ _ _ _ => simp [Ty.at] at ht
  | Step.snd :: path, t, v, n, t', h, ht => by
    cases h with
    | pair l r v1 v2 n1 n2 total h1 h2 htot =>
      simp only [Ty.at] at ht
      obtain ⟨w, nw, ctx, hg, hw, hn, hset⟩ := Owns.path path h2 ht
      refine ⟨w, nw, n1 + ctx, by simpa [Val.getAt] using hg, hw, ?_, ?_⟩
      · subst htot hn
        exact Cnt.ext fun a => by simp; omega
      · intro w' n' hw'
        obtain ⟨v2', hs, ho⟩ := hset w' n' hw'
        refine ⟨.pair v1 v2', by simp [Val.setAt, hs], ?_⟩
        refine Owns.pair l r v1 v2' n1 _ _ h1 ho ?_
        subst htot
        exact Cnt.ext fun a => by simp; omega
    | unit => simp [Ty.at] at ht
    | int => simp [Ty.at] at ht
    | lin => simp [Ty.at] at ht
    | box => simp [Ty.at] at ht
    | enumLeft _ _ _ _ _ => simp [Ty.at] at ht
    | enumRight _ _ _ _ _ => simp [Ty.at] at ht

theorem Owns.replace {m : Mem} {t : Ty} {v : Val} {n : Cnt} (h : Owns m t v n) (b : Addr)
    (hb : n b = 1) :
    ∃ tb w0 nin ctx, m b = some w0 ∧ Owns m tb w0 nin ∧ n = ctx + Cnt.one b + nin ∧
      ctx b = 0 ∧ nin b = 0 ∧
      ∀ w1 n1, Owns m tb w1 n1 → n1 b = 0 →
        Owns (m.set b (some w1)) t v (ctx + Cnt.one b + n1) := by
  induction h with
  | unit => simp at hb
  | int => simp at hb
  | lin a ha =>
    by_cases hab : b = a
    · subst hab
      refine ⟨.unit, .unit, 0, 0, ha, Owns.unit, ?_, rfl, rfl, ?_⟩
      · exact Cnt.ext fun a => by simp
      · intro w1 n1 hw hn1
        cases hw
        have h := Owns.lin (m := m.set b (some .unit)) b (by simp)
        have e : (0 + Cnt.one b + 0 : Cnt) = Cnt.one b := Cnt.ext fun a => by simp
        rw [e]
        exact h
    · simp [hab] at hb
  | box a t w nin total ha hin htot ih =>
    subst htot
    by_cases hab : b = a
    · subst hab
      refine ⟨t, w, nin, 0, ha, hin, ?_, rfl, ?_, ?_⟩
      · exact Cnt.ext fun a => by simp
      · simpa using hb
      · intro w1 n1 hw hn1
        refine Owns.box b t w1 n1 _ (by simp) ?_ ?_
        · exact Owns.frame hw (fun a hn => by
            have : a ≠ b := fun e => by subst e; omega
            simp [this])
        · exact Cnt.ext fun a => by simp
    · have hin' : nin b = 1 := by simpa [hab] using hb
      obtain ⟨tb, w0, nin', ctx, hw0, hown, hn, hctx, hnin, hrep⟩ := ih hin'
      refine ⟨tb, w0, nin', Cnt.one a + ctx, hw0, hown, ?_, ?_, hnin, ?_⟩
      · subst hn
        exact Cnt.ext fun x => by simp; omega
      · simp [hab, hctx]
      · intro w1 n1 hw hn1
        have hrep' := hrep w1 n1 hw hn1
        refine Owns.box a t w _ _ ?_ hrep' ?_
        · simp [Ne.symm hab, ha]
        · exact Cnt.ext fun x => by simp; omega
  | pair l r v1 v2 n1 n2 total h1 h2 htot ih1 ih2 =>
    subst htot
    simp at hb
    by_cases hz : n1 b = 0
    · have hb2 : n2 b = 1 := by omega
      obtain ⟨tb, w0, nin', ctx, hw0, hown, hn, hctx, hnin, hrep⟩ := ih2 hb2
      refine ⟨tb, w0, nin', n1 + ctx, hw0, hown, ?_, ?_, hnin, ?_⟩
      · subst hn
        exact Cnt.ext fun x => by simp; omega
      · simp [hz, hctx]
      · intro w1 n1' hw hn1'
        refine Owns.pair l r v1 v2 n1 _ _ ?_ (hrep w1 n1' hw hn1') ?_
        · exact Owns.frame h1 (fun a ha => by
            have : a ≠ b := fun e => by subst e; omega
            simp [this])
        · exact Cnt.ext fun x => by simp; omega
    · have hb1 : n1 b = 1 := by omega
      have hz2 : n2 b = 0 := by omega
      obtain ⟨tb, w0, nin', ctx, hw0, hown, hn, hctx, hnin, hrep⟩ := ih1 hb1
      refine ⟨tb, w0, nin', ctx + n2, hw0, hown, ?_, ?_, hnin, ?_⟩
      · subst hn
        exact Cnt.ext fun x => by simp; omega
      · simp [hz2, hctx]
      · intro w1 n1' hw hn1'
        refine Owns.pair l r v1 v2 _ n2 _ (hrep w1 n1' hw hn1') ?_ ?_
        · exact Owns.frame h2 (fun a ha => by
            have : a ≠ b := fun e => by subst e; omega
            simp [this])
        · exact Cnt.ext fun x => by simp; omega
  | enumLeft l r v n hpayload ih =>
    obtain ⟨tb, w0, nin, ctx, hw0, hown, hn, hctx, hnin, hrep⟩ := ih hb
    refine ⟨tb, w0, nin, ctx, hw0, hown, hn, hctx, hnin, fun w1 n1' hw hn1' => ?_⟩
    exact Owns.enumLeft l r v _ (hrep w1 n1' hw hn1')
  | enumRight l r v n hpayload ih =>
    obtain ⟨tb, w0, nin, ctx, hw0, hown, hn, hctx, hnin, hrep⟩ := ih hb
    refine ⟨tb, w0, nin, ctx, hw0, hown, hn, hctx, hnin, fun w1 n1' hw hn1' => ?_⟩
    exact Owns.enumRight l r v _ (hrep w1 n1' hw hn1')

end MosaicCore
