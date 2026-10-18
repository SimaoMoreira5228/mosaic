import MosaicCore.Proofs.StmtExit

namespace MosaicCore

theorem Inv.cons_shape {σ : AState} {c : Config} {fl : Cnt} {x : Var} {a : Addr}
    {env0 : List (Var × Addr)} (hI : Inv σ c fl) (henv : c.env = (x, a) :: env0) :
    ∃ i σ0, σ = (x, i) :: σ0 := by
  obtain ⟨e, hE, _, _⟩ := hI
  rw [henv] at hE
  cases hE with
  | cons _ info _ _ _ _ σ0 _ _ _ _ => exact ⟨info, σ0, rfl⟩

theorem lookup_none_not_mem {σ : AState} {x : Var} (h : σ.lookup x = none) :
    x ∉ σ.map Prod.fst := by
  induction σ with
  | nil => simp
  | cons e rest ih =>
    obtain ⟨y, i⟩ := e
    by_cases hxy : x = y
    · subst hxy; simp [List.lookup] at h
    · have hb : (x == y) = false := beq_false_of_ne hxy
      have h' : List.lookup x rest = none := by
        simpa only [List.lookup, hb, cond_false] using h
      simp [hxy, ih h']

theorem filter_head {σ0 : AState} {x : Var} {i : VarInfo} (hN : NodupKeys ((x, i) :: σ0)) :
    ((x, i) :: σ0).filter (fun (y, _) => y != x) = σ0 := by
  unfold NodupKeys at hN
  simp only [List.map_cons, List.nodup_cons] at hN
  simp only [List.filter_cons]
  have : (x != x) = false := by simp
  simp only [this]
  simp only [Bool.false_eq_true, ↓reduceIte]
  apply List.filter_eq_self.mpr
  intro e he
  obtain ⟨y, j⟩ := e
  have : y ≠ x := fun h => hN.1 (by rw [← h]; exact List.mem_map_of_mem (f := Prod.fst) he)
  simp [this]

theorem run_letIn (sigs : List Sig) (σ σ' : AState) (live : List Var) (x : Var) (init : Expr)
    (body : Stmt) (hb : init.fragOK sigs = true)
    (hbody : ∀ σb σ1, checkStmt sigs σb live body = .ok σ1 → RunSpec sigs σb σ1 body)
    (h : checkStmt sigs σ live (.letIn x init body) = .ok σ') :
    RunSpec sigs σ σ' (.letIn x init body) := by
  obtain ⟨hnone, t, ht, σ1, hbc, hexit⟩ := letIn_inv h
  intro c rest fl hI hres
  have hR := hI.noRefs hres
  obtain ⟨envC, hE, hN, hA⟩ := hI
  obtain ⟨p, envC', nv, nc, hev, hE', hown, hcons, hA', hfr⟩ :=
    eval_okF sigs init σ (body.vars ++ live) [] t ht hb
      (c.withKs (Task.run body :: rest)) [] envC fl hE hN (hA.withKs _) (hR.withKs _)
  have hN' := nodup_of_env hE hE' hN
  have hfree : (envC' + fl + nv + nc) p.next = 0 := hA'.free_next
  simp only [Cnt.add_apply] at hfree
  let m1 := p.mem.set p.next (some p.value)
  let c1 : Config := (c.withMN m1 (p.next + 1)).withEnv ((x, p.next) :: c.env)
  let entry : VarInfo := ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩
  have hm1 : ∀ b, b ≠ p.next → m1 b = p.mem b := fun b hb => by simp [m1, hb]
  have hEnew : EnvOK m1 ((x, entry) :: t.state) ((x, p.next) :: c.env) (Cnt.one p.next + nv + envC') := by
    refine EnvOK.cons x entry p.next nv envC' _ t.state c.env ⟨p.value, by simp [m1], ?_⟩ ?_ rfl
    · exact Owns.frame hown (fun b hb => hm1 b (fun e => by subst e; omega))
    · exact hE'.frame (fun b hb => hm1 b (fun e => by subst e; omega))
  have hR1 : NoRefs c1 := NoRefs.of_env (c := c1) hEnew hR.2
  have hAc : Acct c1 ((Cnt.one p.next + nv + envC') + fl + nc) := by
    have := hA'.alloc (c' := c1) (v := p.value) rfl rfl
    exact this.congr (Cnt.ext fun y => by simp <;> omega)
  have hN1 : NodupKeys ((x, entry) :: t.state) := by
    have hk := lookup_none_not_mem (σ := σ) (by simpa using hnone)
    have hk' : x ∉ t.state.map Prod.fst := by
      have k1 : t.state.map Prod.fst = c.env.map Prod.fst := hE'.keys
      rw [k1, ← hE.keys]; exact hk
    unfold NodupKeys at hN' ⊢
    simp only [List.map_cons, List.nodup_cons]
    exact ⟨hk', hN'⟩
  have hdef : step sigs (c.withKs (Task.run (.letIn x init body) :: rest)) =
      (evalExpr sigs (c.withKs (Task.run body :: rest)) [] [] init).bind fun p =>
        some (((c.withMN (p.mem.set p.next (some p.value)) (p.next + 1)).withEnv
          ((x, p.next) :: c.env)).withKs
            (p.consumed.map Task.consumeVal ++ Task.run body :: Task.exitScope p.next :: rest)) :=
    rfl
  have hstep : step sigs (c.withKs (Task.run (.letIn x init body) :: rest)) =
      some (c1.withKs (p.consumed.map Task.consumeVal ++ Task.run body ::
        Task.exitScope p.next :: rest)) := by
    rw [hdef, hev]
    rfl
  have hOL : OwnsList c1.mem p.consumed nc := OwnsList.frame hcons (fun b hb => hm1 b
    (fun e => by subst e; omega))
  have hc1 := consume_list_ok sigs p.consumed nc c1 (Task.run body :: Task.exitScope p.next :: rest)
    hOL hR1 (fun b => by have := hAc.le b; simp at this; omega)
  let c2 := c1.withMem (c1.mem.erase nc)
  have hE2 : EnvOK c2.mem ((x, entry) :: t.state) c2.env (Cnt.one p.next + nv + envC') :=
    hEnew.frame (fun b hb => by
      have := hAc.le b
      simp [c2, c1, Mem.erase_apply]
      simp at this hb
      omega)
  have hI2 : Inv ((x, entry) :: t.state) c2 fl :=
    ⟨_, hE2, hN1, (hAc.erase (c' := c2) (tot := (Cnt.one p.next + nv + envC') + fl) rfl rfl)⟩
  obtain ⟨c3, hr3, hI3, he3, hres3, hde3, hfr3⟩ :=
    hbody _ σ1 hbc c2 (Task.exitScope p.next :: rest) fl hI2 hres
  have henv3 : c3.env = (x, p.next) :: c.env := he3
  obtain ⟨i1, σ0, rfl⟩ := hI3.cons_shape henv3
  obtain ⟨info, hl, hlin, rfl⟩ := exitVar_inv hexit
  simp only [List.lookup, beq_self_eq_true, Bool.cond_true, Option.some.injEq] at hl
  subst hl
  have hN3 : NodupKeys ((x, i1) :: σ0) := hI3.choose_spec.2.1
  obtain ⟨c4, hr4, hI4, he4, hres4, hde4, hfr4⟩ :=
    exit_scope sigs c3 rest x p.next i1 σ0 c.env fl hI3 henv3 (by rw [hres3]; exact hres) hlin
  rw [filter_head hN3]
  refine ⟨c4, ?_, hI4, he4, by rw [hres4, hres3]; rfl, by rw [hde4, hde3]; rfl, ?_⟩
  · refine Reaches.step hstep (Reaches.trans hc1 (Reaches.trans hr3 hr4))
  · intro b hb
    have := hAc.le b
    have hba : b ≠ p.next := fun e => by subst e; simp at this; omega
    rw [hfr4 b hb, hfr3 b hb]
    simp [c2, c1, Mem.erase_apply, hm1 b hba]
    have h2 : nc b = 0 := by
      simp [hba] at this
      omega
    rw [if_neg (by omega)]
    exact hfr b hb

end MosaicCore
