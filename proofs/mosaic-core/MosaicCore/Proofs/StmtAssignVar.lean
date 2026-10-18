import MosaicCore.Proofs.AssignPhases

namespace MosaicCore

theorem varOK_old {m : Mem} {i : VarInfo} {a : Addr} {n : Cnt} (h : VarOK m i a n)
    (hlin : (i.init = .avail ∨ i.init = .maybe) → i.ty.hasLinear = false) :
    ∃ old, m a = some old ∧ OldOK m i.ty old n := by
  obtain ⟨old, hm, hk⟩ := h
  refine ⟨old, hm, ?_⟩
  cases hi : i.init with
  | uninit => simp only [hi] at hk; exact Or.inl hk
  | avail => simp only [hi] at hk; exact Or.inr ⟨hk, hlin (Or.inl hi)⟩
  | moved => simp only [hi] at hk; exact Or.inl hk
  | maybe =>
    simp only [hi] at hk
    rcases hk with hk | hk
    · exact Or.inl hk
    · exact Or.inr ⟨hk, hlin (Or.inr hi)⟩

theorem run_assign_var (sigs : List Sig) (σ σ' : AState) (live : List Var) (x : Var)
    (value : Expr) (hb : value.fragOK sigs = true)
    (h : checkAssign sigs σ live (.var x) value = .ok σ') :
    RunSpec sigs σ σ' (.assign (.var x) value) := by
  obtain ⟨t, i, ht, hl, hty, hlin, rfl⟩ := assign_var_inv h
  intro c rest fl hI hres
  have hR := hI.noRefs hres
  obtain ⟨envC, hE, hN, hA⟩ := hI
  obtain ⟨p, envC', nv, nc, hev, hE', hown, hcons, hA', hfr⟩ :=
    eval_okF sigs value σ (x :: live) [] t ht hb (c.withKs rest) [x] envC fl hE hN (hA.withKs rest)
      (hR.withKs rest)
  have hN' := nodup_of_env hE hE' hN
  obtain ⟨a, nold, ctx, hel, hv, he, hcl⟩ := hE'.split hN' hl
  obtain ⟨old, hmold, hold⟩ := varOK_old hv hlin
  let c0 := c.withKs rest
  let c1 := (c0.withMN p.mem p.next).withKs rest
  have hle : ∀ y, ctx y + (Cnt.one a y) + nold y + fl y + nv y + nc y ≤ 1 := fun y => by
    have := hA'.le y
    rw [he] at this
    simpa using this
  have hna : nold a = 0 := by have := hle a; simp at this; omega
  have hnca : nc a = 0 := by have := hle a; simp at this; omega
  have hnva : nv a = 0 := by have := hle a; simp at this; omega
  have hctxa : ctx a = 0 := by have := hle a; simp at this; omega
  have hfla : fl a = 0 := by have := hle a; simp at this; omega
  have hR1 : NoRefs c1 := NoRefs.of_env (c := c1) hE' hR.2
  have hel' : c.env.lookup x = some a := hel
  have hres1 : resolve c1 [] (.var x) = some (⟨a, []⟩, false) := by
    simp [resolve, hel', c1, c0]
  have hacc := accessRef_ok hR1 hres1 [] .exclusive
  have hrefs : p.value.refs = [] := Owns.refs hown
  have hdef : step sigs (c.withKs (Task.run (.assign (.var x) value) :: rest)) =
      (evalExpr sigs c0 [x] [] value).bind fun p =>
        (accessRef ((c0.withMN p.mem p.next).withKs rest) [] p.value.refs .exclusive (.var x)).bind
          fun r => (p.mem.read r).bind fun old =>
            some (((c0.withMN p.mem p.next).withKs rest).withKs
              (p.consumed.map Task.consumeVal ++ Task.dropVal old :: Task.storeVal r p.value ::
                rest)) := rfl
  have hstep : step sigs (c.withKs (Task.run (.assign (.var x) value) :: rest)) =
      some (c1.withKs (p.consumed.map Task.consumeVal ++ Task.dropVal old ::
        Task.storeVal ⟨a, []⟩ p.value :: rest)) := by
    rw [hdef, hev]
    simp only [Option.bind_some, hrefs]
    rw [hacc]
    simp only [Option.bind_some, Mem.read_root hmold]
    rfl
  let m3 := (p.mem.erase nc).erase nold
  have hm3a : m3 a = some old := by simp [m3, hna, hnca, hmold]
  have hwr := Mem.write_root (w := p.value) hm3a
  have hph := assign_phases sigs c1 p.consumed nc old i.ty nold ⟨a, []⟩ p.value
    (m3.set a (some p.value)) rest hcons hR1 (fun b => by have := hle b; simp; omega) hold hwr
  let m2 := m3.set a (some p.value)
  have hm2 : ∀ b, b ≠ a → nc b = 0 → nold b = 0 → m2 b = p.mem b := fun b hba h1 h2 => by
    simp [m2, m3, hba, h1, h2]
  have hm2a : m2 a = some p.value := by simp [m2]
  have hag : ∀ b, 0 < ctx b → m2 b = p.mem b := fun b hb => by
    have := hle b
    have hba : b ≠ a := fun e => by subst e; omega
    exact hm2 b hba (by omega) (by omega)
  have hownF : Owns m2 i.ty p.value nv := by
    rw [hty]
    exact Owns.frame hown (fun b hb => by
      have := hle b
      have hba : b ≠ a := fun e => by subst e; omega
      exact hm2 b hba (by omega) (by omega))
  have hEnew : EnvOK m2 (t.state.update x fun j =>
      { j with init := Init.avail, loans := loansFor i.ty t.loans }) c.env (ctx + Cnt.one a + nv) := by
    rw [AState.update_const t.state x i _ hN' hl]
    exact hcl m2 { i with init := Init.avail, loans := loansFor i.ty t.loans } nv hag
      ⟨p.value, hm2a, hownF⟩
  refine ⟨(c0.withMN p.mem p.next).withMem m2, Reaches.step hstep hph, ?_, rfl, rfl, rfl, ?_⟩
  · refine ⟨ctx + Cnt.one a + nv, hEnew, nodup_of_env hE hEnew hN, ?_⟩
    have hb1 : Acct ((c0.withMN p.mem p.next).withMem (p.mem.erase nc))
        ((envC' + fl + nv)) := hA'.erase rfl rfl
    have hb2 : Acct ((c0.withMN p.mem p.next).withMem ((p.mem.erase nc).erase nold))
        (ctx + Cnt.one a + fl + nv) :=
      (hb1.congr (Cnt.ext fun y => by simp [he] <;> omega)).erase rfl rfl
    have hb3 := hb2.rewrite (c' := (c0.withMN p.mem p.next).withMem m2) (fun b => by
      by_cases e : b = a
      · subst e; simp [m2, m3, hna, hnca, hmold]
      · simp [m2, m3, e]) rfl
    exact hb3.congr (Cnt.ext fun y => by simp <;> omega)
  · intro b hb
    have := hle b
    have hba : b ≠ a := fun e => by subst e; omega
    show m2 b = c.mem b
    rw [hm2 b hba (by omega) (by omega)]
    exact hfr b hb

end MosaicCore
