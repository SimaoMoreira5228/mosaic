import MosaicCore.Proofs.TryRun
import MosaicCore.Proofs.FuncLocals

namespace MosaicCore

def RunSpecTR (sigs : List Sig) (σ σ' : AState) (s : Stmt) : Prop :=
  ∀ (c : Config) (rest : List Task),
    Inv σ c 0 → c.result = none → c.defers = [] →
    (∃ c' fl', Reaches sigs (c.withKs (Task.run s :: rest)) (c'.withKs rest) ∧
        Inv σ' c' fl' ∧ c'.env = c.env ∧ ResOwn c' fl' ∧ c'.defers = c.defers)
    ∨
    (∃ c', Reaches sigs (c.withKs (Task.run s :: rest)) c' ∧ Inv [] c' 0 ∧
        c'.env = [] ∧ c'.defers = [] ∧ c'.ks = [] ∧
        ∃ v t, c'.result = some v ∧ Owns c'.mem t v 0)

theorem run_ret_tr (sigs : List Sig) (σ : AState) (e : Expr) (r : Typed)
    (hb : e.fragOK sigs = true) (h : checkExpr sigs σ [] [] e = .ok r) :
    RunSpecTR sigs σ r.state (.ret e) := by
  intro c rest hI hnone hdef
  obtain ⟨c', fl', hr, hI', he, hown, hde⟩ :=
    run_ret sigs σ e r hb h c rest hI hnone
  exact Or.inl ⟨c', fl', hr, hI', he, hown, by rw [hde, hdef]⟩

theorem run_seq_tr (sigs : List Sig) (σ σ1 σ2 : AState) (a b : Stmt)
    (ha : RunSpecT sigs σ σ1 a) (hb : RunSpecTR sigs σ1 σ2 b) :
    RunSpecTR sigs σ σ2 (.seq a b) := by
  intro c rest hI hnone hdef
  have hres : (c.result.map Val.refs).getD [] = [] := by rw [hnone]; rfl
  have hDef : DefersInv σ c.defers := by
    rw [hdef]
    exact DefersInv.nil σ
  have hseq : step sigs (c.withKs (Task.run (.seq a b) :: rest)) =
      some (c.withKs (Task.run a :: Task.run b :: rest)) := by
    simp [step, stepStmt, Config.withKs]
  rcases ha c (Task.run b :: rest) hI hres hnone hDef with
    ⟨c1, hr1, hI1, he1, hnone1, hdef1, _⟩ |
    ⟨cR, hr1, hI1, he1, hdefR, hksR, v, t, hvR, hownR⟩
  · have hres1 : (c1.result.map Val.refs).getD [] = [] := by rw [hnone1]; rfl
    have hdef1' : c1.defers = [] := by rw [hdef1, hdef]
    rcases hb c1 rest hI1 hnone1 hdef1' with
      ⟨c2, fl2, hr2, hI2, he2, hown2, hde2⟩ |
      ⟨cR, hr2, hI2, heR, hdeR, hksR, v, t, hvR, hownR⟩
    · refine Or.inl ⟨c2, fl2, Reaches.step hseq (Reaches.trans hr1 hr2), hI2,
        by rw [he2, he1], hown2, by rw [hde2, hdef1, hdef]⟩
    · exact Or.inr ⟨cR, Reaches.step hseq (Reaches.trans hr1 hr2), hI2, heR,
        hdeR, hksR, v, t, hvR, hownR⟩
  · exact Or.inr ⟨cR, Reaches.step hseq hr1, hI1, he1, hdefR, hksR, v, t, hvR, hownR⟩

theorem run_letIn_tr (sigs : List Sig) (σ σ' : AState) (live : List Var) (x : Var)
    (init : Expr) (body : Stmt) (hb : init.fragOK sigs = true) (t : Typed)
    (L : List Var) (ht : checkExpr sigs σ L [] init = .ok t)
    (hnone : (σ.lookup x).isNone = true) (σ1 : AState)
    (hbody : RunSpecTR sigs ((x, (⟨t.ty, Init.avail, loansFor t.ty t.loans⟩ : VarInfo)) ::
      t.state) σ1 body)
    (hexit : ∃ lv gh, exitVar σ1 lv gh x = .ok σ') :
    RunSpecTR sigs σ σ' (.letIn x init body) := by
  intro c rest hI hres0 hdef
  have hres : (c.result.map Val.refs).getD [] = [] := by rw [hres0]; rfl
  have hR := Inv.noRefs hI hres
  obtain ⟨envC, hE, hN, hA⟩ := hI
  obtain ⟨p, envC', nv, nc, hev, hE', hown, hcons, hA', _⟩ :=
    eval_okF sigs init σ L [] t ht hb
      (c.withKs (Task.run body :: rest)) [] envC 0 hE hN
      (hA.withKs _ |>.congr (Cnt.ext fun y => by simp)) (hR.withKs _)
  have hN' := nodup_of_env hE hE' hN
  have hfree : (envC' + 0 + nv + nc) p.next = 0 := hA'.free_next
  simp only [Cnt.add_apply] at hfree
  let m1 := p.mem.set p.next (some p.value)
  let c1 : Config := (c.withMN m1 (p.next + 1)).withEnv ((x, p.next) :: c.env)
  let entry : VarInfo := ⟨t.ty, Init.avail, loansFor t.ty t.loans⟩
  have hm1 : ∀ b, b ≠ p.next → m1 b = p.mem b := fun b hb => by simp [m1, hb]
  have hEnew : EnvOK m1 ((x, entry) :: t.state) ((x, p.next) :: c.env)
      (Cnt.one p.next + nv + envC') := by
    refine EnvOK.cons x entry p.next nv envC' _ t.state c.env ⟨p.value, by simp [m1], ?_⟩ ?_ rfl
    · exact Owns.frame hown (fun b hb => hm1 b (fun e => by subst e; omega))
    · exact hE'.frame (fun b hb => hm1 b (fun e => by subst e; omega))
  have hR1 : NoRefs c1 := NoRefs.of_env (c := c1) hEnew hR.2
  have hAc : Acct c1 ((Cnt.one p.next + nv + envC') + 0 + nc) := by
    have := hA'.alloc (c' := c1) (v := p.value) rfl rfl
    exact this.congr (Cnt.ext fun y => by simp <;> omega)
  have hN1 : NodupKeys ((x, entry) :: t.state) := by
    have hk := lookup_none_not_mem (σ := σ) (by simpa using hnone)
    have hk' : x ∉ t.state.map Prod.fst := by
      have k1 : t.state.map Prod.fst = c.env.map Prod.fst := hE'.keys
      rw [k1, ← hE.keys]
      exact hk
    unfold NodupKeys at hN' ⊢
    simp only [List.map_cons, List.nodup_cons]
    exact ⟨hk', hN'⟩
  have hdef2 : c1.defers = [] := by
    have hc1d : c1.defers = c.defers := rfl
    rw [hc1d, hdef]
  have hstep : step sigs (c.withKs (Task.run (.letIn x init body) :: rest)) =
      some (c1.withKs (p.consumed.map Task.consumeVal ++ Task.run body ::
        Task.exitScope p.next :: rest)) := by
    have hdefStep : step sigs (c.withKs (Task.run (.letIn x init body) :: rest)) =
        (evalExpr sigs (c.withKs (Task.run body :: rest)) [] [] init).bind fun p =>
          some (((c.withMN (p.mem.set p.next (some p.value)) (p.next + 1)).withEnv
            ((x, p.next) :: c.env)).withKs
              (p.consumed.map Task.consumeVal ++ Task.run body :: Task.exitScope p.next :: rest)) :=
      rfl
    rw [hdefStep, hev]
    rfl
  have hOL : OwnsList c1.mem p.consumed nc := OwnsList.frame hcons (fun b hb => hm1 b
    (fun e => by subst e; omega))
  have hc1 := consume_list_ok sigs p.consumed nc c1
    (Task.run body :: Task.exitScope p.next :: rest) hOL hR1
    (fun b => by have := hAc.le b; simp at this; omega)
  let c2 := c1.withMem (c1.mem.erase nc)
  have hE2 : EnvOK c2.mem ((x, entry) :: t.state) c2.env (Cnt.one p.next + nv + envC') :=
    hEnew.frame (fun b hb => by
      have := hAc.le b
      simp [c2, c1, Mem.erase_apply]
      simp at this hb
      omega)
  have hI2 : Inv ((x, entry) :: t.state) c2 0 :=
    ⟨Cnt.one p.next + nv + envC', hE2, hN1,
      (hAc.erase (c' := c2) (tot := (Cnt.one p.next + nv + envC') + 0) rfl rfl).congr
        (Cnt.ext fun y => by simp)⟩
  have hnone2 : c2.result = none := by simp [c2, c1, hres0]
  have hdef2' : c2.defers = [] := by
    have hc2d : c2.defers = c1.defers := rfl
    rw [hc2d, hdef2]
  rcases hbody c2 (Task.exitScope p.next :: rest) hI2 hnone2 hdef2' with
    ⟨c3, fl3, hr3, hI3, he3, hown3, hde3⟩ |
    ⟨cR, hrR, hIR, heR, hdeR, hksR, v, tt, hresR, hownR⟩
  · have henv3 : c3.env = (x, p.next) :: c.env := by simpa [c2, c1] using he3
    have hres3 : (c3.result.map Val.refs).getD [] = [] := by
      obtain ⟨v, t', hv, ho⟩ := hown3
      rw [hv]; exact Owns.refs ho
    obtain ⟨i1, σ0, hArm⟩ := hI3.cons_shape henv3
    rw [hArm] at hI3
    obtain ⟨lv, gh, hexit'⟩ := hexit
    obtain ⟨info, hl, hlin, hσ⟩ := exitVar_inv hexit'
    rw [hArm] at hl hσ
    have hinfo : info = i1 := by simpa [List.lookup] using hl.symm
    subst info
    have hN3 : NodupKeys ((x, i1) :: σ0) := hI3.choose_spec.2.1
    have hσ' : σ' = σ0 := by rw [hσ, filter_head hN3]
    obtain ⟨c4, hr4, hI4, he4, hres4, hde4, hfr4⟩ :=
      exit_scope sigs c3 rest x p.next i1 σ0 c.env fl3 hI3 henv3 hres3 hlin
    refine Or.inl ⟨c4, fl3, ?_, ?_, he4, ?_, ?_⟩
    · exact Reaches.step hstep (Reaches.trans hc1 (Reaches.trans hr3 hr4))
    · simpa [hσ'] using hI4
    · obtain ⟨v, t', hv, ho⟩ := hown3
      exact ⟨v, t', by rw [hres4]; exact hv, Owns.frame ho (fun b hb => hfr4 b hb)⟩
    · rw [hde4, hde3, hdef2']
      exact hdef.symm
  · refine Or.inr ⟨cR, Reaches.step hstep (Reaches.trans hc1 hrR), hIR, heR, hdeR,
      hksR, v, tt, hresR, hownR⟩

theorem run_locals_tr (sigs : List Sig) (LV : List Var) (g : List Loan) :
    ∀ (locals : List (Var × Expr)) (σ σ1 : AState),
      bindLocals sigs LV locals σ = .ok σ1 → (∀ p ∈ locals, p.2.fragOK sigs = true) →
      ∀ (inner : Stmt) (σ2 σ3 : AState), RunSpecTR sigs σ1 σ2 inner →
        exitAll σ2 g (locals.reverse.map Prod.fst) = .ok σ3 →
        RunSpecTR sigs σ σ3 (locals.foldr (fun p acc => Stmt.letIn p.1 p.2 acc) inner)
  | [], σ, σ1, hbl, _, inner, σ2, σ3, hin, hex => by
    simp [bindLocals, pure, Except.pure] at hbl
    subst hbl
    simp [exitAll, pure, Except.pure] at hex
    subst hex
    simpa using hin
  | (x, e) :: rest, σ, σ1, hbl, hnb, inner, σ2, σ3, hin, hex => by
    obtain ⟨hnone, t, ht, hbl'⟩ := bindLocals_cons_inv hbl
    have hex' : exitAll σ2 g (rest.reverse.map Prod.fst ++ [x]) = .ok σ3 := by
      simpa using hex
    obtain ⟨σ4, h1, h2⟩ := exitAll_append g _ _ σ2 σ3 hex'
    have hrest := run_locals_tr sigs LV g rest _ σ1 hbl'
      (fun p hp => hnb p (List.mem_cons_of_mem _ hp)) inner σ2 σ4 hin h1
    simp only [List.foldr_cons]
    exact run_letIn_tr sigs σ σ3 [] x e _ (hnb (x, e) (List.mem_cons_self ..)) t _ ht hnone σ4
      hrest ⟨[], g, exitAll_single h2⟩

end MosaicCore
