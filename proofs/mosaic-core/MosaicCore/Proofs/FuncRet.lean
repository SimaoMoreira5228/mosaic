import MosaicCore.Proofs.StmtAll

namespace MosaicCore

def Config.withResult (c : Config) (r : Option Val) : Config := { c with result := r }

@[simp] theorem Config.withResult_mem (c : Config) (r : Option Val) : (c.withResult r).mem = c.mem :=
  rfl

@[simp] theorem Config.withResult_next (c : Config) (r : Option Val) :
    (c.withResult r).next = c.next := rfl

@[simp] theorem Config.withResult_env (c : Config) (r : Option Val) :
    (c.withResult r).env = c.env := rfl

@[simp] theorem Config.withResult_result (c : Config) (r : Option Val) :
    (c.withResult r).result = r := rfl

@[simp] theorem Config.withResult_ks (c : Config) (r : Option Val) : (c.withResult r).ks = c.ks :=
  rfl

def ResOwn (c : Config) (fl : Cnt) : Prop :=
  ∃ v t, c.result = some v ∧ Owns c.mem t v fl

def RunSpecR (sigs : List Sig) (σ σ' : AState) (s : Stmt) : Prop :=
  ∀ (c : Config) (rest : List Task),
    Inv σ c 0 → c.result = none →
    ∃ c' fl', Reaches sigs (c.withKs (Task.run s :: rest)) (c'.withKs rest) ∧ Inv σ' c' fl' ∧
      c'.env = c.env ∧ ResOwn c' fl' ∧ c'.defers = c.defers

theorem run_ret (sigs : List Sig) (σ : AState) (e : Expr) (r : Typed) (hb : e.fragOK sigs = true)
    (h : checkExpr sigs σ [] [] e = .ok r) : RunSpecR sigs σ r.state (.ret e) := by
  intro c rest hI hres
  have hR : NoRefs c := hI.noRefs (by rw [hres]; rfl)
  obtain ⟨envC, hE, hN, hA⟩ := hI
  obtain ⟨p, envC', nv, nc, hev, hE', hown, hcons, hA', hfr⟩ :=
    eval_okF sigs e σ [] [] r h hb (c.withKs rest) [] envC 0 hE hN
      (hA.withKs rest |>.congr (Cnt.ext fun y => by simp)) (hR.withKs rest)
  have hN' := nodup_of_env hE hE' hN
  let c1 : Config := (((c.withMN p.mem p.next).withResult (some p.value)).withKs rest)
  have hR1 : NoRefs c1 := ⟨hE'.refs, by simp [c1, Owns.refs hown]⟩
  have hdef : step sigs (c.withKs (Task.run (.ret e) :: rest)) =
      (evalExpr sigs (c.withKs rest) [] [] e).bind fun p =>
        some (((c.withMN p.mem p.next).withResult (some p.value)).withKs
          (p.consumed.map Task.consumeVal ++ rest)) := rfl
  have hstep : step sigs (c.withKs (Task.run (.ret e) :: rest)) =
      some (c1.withKs (p.consumed.map Task.consumeVal ++ rest)) := by
    rw [hdef, hev]
    rfl
  have hc := consume_list_ok sigs p.consumed nc c1 rest hcons hR1
    (fun b => by have := hA'.le b; simp at this; omega)
  let c2 := c1.withMem (c1.mem.erase nc)
  have hz : ∀ b, 0 < envC' b + nv b → nc b = 0 := fun b hb => by
    have := hA'.le b
    simp at this
    omega
  refine ⟨c2, nv, Reaches.step hstep hc, ?_, rfl, ?_, ?_⟩
  · have hE2 : EnvOK c2.mem r.state c2.env envC' :=
      hE'.frame (fun b hb => by simp [c2, c1, Mem.erase_apply, hz b (by omega)])
    exact ⟨envC', hE2, nodup_of_env hE hE2 hN, (hA'.erase (c' := c2)
      (tot := envC' + nv) rfl rfl).congr (Cnt.ext fun y => by simp)⟩
  · exact ⟨p.value, r.ty, rfl, Owns.frame hown (fun b hb =>
      by simp [c2, c1, Mem.erase_apply, hz b (by omega)])⟩
  · show c2.defers = c.defers
    rfl

theorem run_seqR (sigs : List Sig) (σ σ1 σ2 : AState) (a b : Stmt) (ha : RunSpec sigs σ σ1 a)
    (hb : RunSpecR sigs σ1 σ2 b) : RunSpecR sigs σ σ2 (.seq a b) := by
  intro c rest hI hres
  obtain ⟨c1, hr1, hI1, he1, hres1, hde1, _⟩ := ha c (Task.run b :: rest) 0 hI (by rw [hres]; rfl)
  obtain ⟨c2, fl, hr2, hI2, he2, hown, hde2⟩ := hb c1 rest hI1 (by rw [hres1, hres])
  refine ⟨c2, fl, ?_, hI2, by rw [he2, he1], hown, by rw [hde2, hde1]⟩
  refine Reaches.step (c1 := c.withKs (Task.run a :: Task.run b :: rest)) ?_ ?_
  · simp [step, stepStmt, Config.withKs]
  · exact Reaches.trans hr1 hr2

theorem run_letInR (sigs : List Sig) (σ σ' : AState) (live : List Var) (x : Var) (init : Expr)
    (body : Stmt) (hb : init.fragOK sigs = true) (t : Typed)
    (L : List Var) (ht : checkExpr sigs σ L [] init = .ok t) (hnone : (σ.lookup x).isNone = true)
    (σ1 : AState)
    (hbody : RunSpecR sigs ((x, (⟨t.ty, Init.avail, loansFor t.ty t.loans⟩ : VarInfo)) :: t.state)
      σ1 body)
    (hexit : ∃ lv gh, exitVar σ1 lv gh x = .ok σ') :
    RunSpecR sigs σ σ' (.letIn x init body) := by
  intro c rest hI hres0
  have hres : (c.result.map Val.refs).getD [] = [] := by rw [hres0]; rfl
  have hR := hI.noRefs hres
  let fl : Cnt := 0
  obtain ⟨envC, hE, hN, hA⟩ := hI
  obtain ⟨p, envC', nv, nc, hev, hE', hown, hcons, hA', hfr⟩ :=
    eval_okF sigs init σ L [] t ht hb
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
  obtain ⟨c3, fl3, hr3, hI3, he3, hown3, hde3⟩ :=
    hbody c2 (Task.exitScope p.next :: rest) hI2 hres0
  have henv3 : c3.env = (x, p.next) :: c.env := he3
  have hres3 : (c3.result.map Val.refs).getD [] = [] := by
    obtain ⟨v, t', hv, ho⟩ := hown3
    rw [hv]; exact Owns.refs ho
  obtain ⟨i1, σ0, rfl⟩ := hI3.cons_shape henv3
  obtain ⟨lv, gh, hexit'⟩ := hexit
  obtain ⟨info, hl, hlin, rfl⟩ := exitVar_inv hexit'
  simp only [List.lookup, beq_self_eq_true, Bool.cond_true, Option.some.injEq] at hl
  subst hl
  have hN3 : NodupKeys ((x, i1) :: σ0) := hI3.choose_spec.2.1
  obtain ⟨c4, hr4, hI4, he4, hres4, hde4, hfr4⟩ :=
    exit_scope sigs c3 rest x p.next i1 σ0 c.env fl3 hI3 henv3 hres3 hlin
  rw [filter_head hN3]
  refine ⟨c4, fl3, ?_, hI4, he4, ?_, ?_⟩
  · exact Reaches.step hstep (Reaches.trans hc1 (Reaches.trans hr3 hr4))
  · obtain ⟨v, t', hv, ho⟩ := hown3
    exact ⟨v, t', by rw [hres4]; exact hv, Owns.frame ho (fun b hb => hfr4 b hb)⟩
  · rw [hde4, hde3]
    rfl

end MosaicCore
