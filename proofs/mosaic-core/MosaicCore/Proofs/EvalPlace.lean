import MosaicCore.Proofs.EvalBasic

namespace MosaicCore

theorem eval_copy (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan) (p : Place)
    (tr : Typed) (h : checkExpr sigs σ live held (.copy p) = .ok tr) :
    EvalSpec sigs σ (.copy p) tr := by
  obtain ⟨info, ha, hav, hcopy, hty, hst⟩ := copy_inv sigs σ live held p tr h
  intro c later envC fl hE hN hA hR
  obtain ⟨r, w, nw, ctx, hres, hrd, hown, he, hcell, hhole⟩ :=
    place_slot hE hN (fun y => by have := hA.le y; simp at this; omega) p info ha hav
  have hz : nw = 0 := Owns.copy_zero hown hcopy
  refine ⟨⟨w, c.mem, c.next, []⟩, envC, 0, 0, ?_, ?_, ?_, ?_, ?_, ?_⟩
  · simp [evalExpr, accessRef_ok hR hres later .shared, hrd, Owns.whole hown, ensure]
  · rw [hst]; exact hE
  · rw [hty]; subst hz; simpa using hown
  · rfl
  · simp
    exact hA.congr (Cnt.ext fun a => by simp)
  · intro b _; rfl

theorem eval_move (sigs : List Sig) (σ : AState) (live : List Var) (held : List Loan) (p : Place)
    (tr : Typed) (h : checkExpr sigs σ live held (.move p) = .ok tr) :
    EvalSpec sigs σ (.move p) tr := by
  obtain ⟨x, i, rfl, hl, hi, hty, hst⟩ := move_inv sigs σ live held p tr h
  intro c later envC fl hE hN hA hR
  obtain ⟨a, n, ctx, hel, hv, he, hcl⟩ := hE.split hN hl
  obtain ⟨v, hmv, hown⟩ := hv.avail hi
  have hle : ∀ y, ctx y + (Cnt.one a y) + n y + fl y ≤ 1 := fun y => by
    have := hA.le y
    rw [he] at this
    simpa using this
  have hna : n a = 0 := by have := hle a; simp at this; omega
  have hctxa : ctx a = 0 := by have := hle a; simp at this; omega
  have hfla : fl a = 0 := by have := hle a; simp at this; omega
  have hres : resolve c [] (.var x) = some (⟨a, []⟩, false) := by simp [resolve, hel]
  have hm1 : (c.mem.set a (some .gone)) a = some .gone := by simp
  refine ⟨⟨v, c.mem.set a (some .gone), c.next, []⟩, ctx + Cnt.one a + 0, n, 0, ?_, ?_, ?_, ?_, ?_, ?_⟩
  · simp [evalExpr, accessRef_ok hR hres later .exclusive, Mem.read_root hmv, Owns.whole hown,
      ensure, Mem.write_root hmv]
  · rw [hst, AState.update_const σ x i _ hN hl]
    refine hcl _ { i with init := Init.moved, loans := [] } 0 (fun b hb => ?_) ⟨.gone, hm1, by simp, rfl⟩
    have : b ≠ a := fun e => by subst e; omega
    simp [this]
  · rw [hty]
    exact Owns.frame hown (fun b hb => by
      have : b ≠ a := fun e => by subst e; omega
      simp [this])
  · rfl
  · have := hA.rewrite (c' := c.withMN (c.mem.set a (some .gone)) c.next) (fun b => by
      by_cases e : b = a
      · subst e; simp [hmv]
      · simp [e]) rfl
    refine Acct.congr this ?_
    exact Cnt.ext fun y => by simp [he] <;> omega
  · intro b hb
    have : b ≠ a := fun e => by subst e; omega
    simp [this]

end MosaicCore
