import MosaicCore.Proofs.FuncExit
import MosaicCore.Proofs.FragCompat
import MosaicCore.Harness

namespace MosaicCore

def BorrowFree (f : Func) : Prop :=
  (∀ p ∈ f.params, ¬ p.2.hasBorrow = true) ∧ (∀ p ∈ f.locals, p.2.noBorrow = true) ∧
    f.body.noBorrow = true ∧ f.result.noBorrow = true

theorem BorrowFree.argBorrowFree (sigs : List Sig) {f : Func} (h : BorrowFree f) :
    ArgBorrowFree sigs f := by
  obtain ⟨hp, hl, hb, hr⟩ := h
  exact ⟨hp, fun p hp' => Expr.fragOK_of_noBorrow sigs _ (hl p hp'),
    Stmt.fragOK_of_noBorrow sigs _ hb, Expr.fragOK_of_noBorrow sigs _ hr⟩

theorem empty_acct : Acct ({ mem := fun _ => none, next := 0, env := [], ks := [], result := none, defers := [] } : Config) 0 :=
  ⟨fun a => by simp, fun a => by simp, fun a _ => rfl⟩

theorem func_runs (sigs : List Sig) (f : Func) (hbf : ArgBorrowFree sigs f)
    (hc : checkFunc sigs f = .ok ()) :
    ∃ c fl, Reaches sigs f.start.config c ∧ c.ks = [] ∧ Inv [] c fl ∧ ResOwn c fl := by
  obtain ⟨hpar, hloc, hbody, hres⟩ := hbf
  unfold checkFunc at hc
  simp only [Except.bind_eq_ok', require_ok] at hc
  obtain ⟨σ0, h0, σ1, h1, σ2, h2, r, h3, _, _, σfin, hex, _⟩ := hc
  have hpf : f.params.foldlM bindParam [] = .ok σ0 := h0
  obtain ⟨e0, hE0, hN0, hA0⟩ := start_params f.params hpar [] [] ⟨fun _ => none, 0, []⟩ 0 σ0
    EnvOK.nil (by simp [NodupKeys]) (by simpa [Builder.cfg] using empty_acct) hpf
  rcases hstart : bindStartParams f.params ⟨fun _ => none, 0, []⟩ [] with ⟨b0, env0⟩
  rw [hstart] at hE0 hA0
  simp only at hE0 hA0
  let c0 : Config := f.start.config
  have hc0 : c0 = { b0.cfg env0 with ks := Task.run f.toStmt :: env0.map fun p => Task.exitScope p.2 } := by
    simp [c0, Func.start, hstart, Builder.cfg]
  have hI0 : Inv σ0 (b0.cfg env0) 0 := ⟨e0, hE0, hN0, hA0.congr (Cnt.ext fun y => by simp)⟩
  have hk1 := bindLocals_keys sigs _ f.locals σ0 σ1 h1 hloc
  have hk2 := stmt_keys sigs f.body σ1 _ σ2 h2 hbody
  have hk3 := expr_keys sigs f.result σ2 [] [] r h3 hres
  have hsplit : exitAll r.state r.loans (f.locals.reverse.map Prod.fst ++ σ0.map Prod.fst) =
      .ok σfin := by
    rw [← hk1, ← hk2, ← hk3]; exact hex
  obtain ⟨σ3, hex1, hex2⟩ := exitAll_append r.loans _ _ r.state σfin hsplit
  have hbodyR := run_seqR sigs σ1 σ2 r.state f.body (.ret f.result)
    (run_stmt sigs f.body σ1 _ σ2 h2 hbody) (run_ret sigs σ2 f.result r hres h3)
  have hlocs := run_locals sigs _ r.loans f.locals σ0 σ1 h1 hloc _ r.state σ3 hbodyR hex1
  obtain ⟨ca, fl, hra, hIa, hea, hown, _⟩ := hlocs (b0.cfg env0)
    (env0.map fun p => Task.exitScope p.2) hI0 rfl
  have hka : σ3.map Prod.fst = σ0.map Prod.fst := by
    obtain ⟨ea, hEa, _, _⟩ := hIa
    obtain ⟨e0', hE0', _, _⟩ := hI0
    rw [hEa.keys, hE0'.keys, hea]
  have hresa : (ca.result.map Val.refs).getD [] = [] := by
    obtain ⟨v, t, hv, ho⟩ := hown
    rw [hv]; exact Owns.refs ho
  obtain ⟨cz, hrz, hIz, hez, hresz, hdez, hfrz⟩ := exits_run sigs r.loans env0 σ3 σfin ca fl hIa
    (by rw [hea]; rfl) hresa (by rw [hka]; exact hex2)
  refine ⟨cz.withKs [], fl, ?_, rfl, ?_, ?_⟩
  · show Reaches sigs c0 _
    rw [hc0]
    exact Reaches.trans hra hrz
  · obtain ⟨ez, hEz, hNz, hAz⟩ := hIz
    have hk := hEz.keys
    rw [hez] at hk
    have hnil : σfin = [] := by simpa using hk
    subst hnil
    exact ⟨ez, hEz, hNz, hAz.withKs []⟩
  · obtain ⟨v, t, hv, ho⟩ := hown
    exact ⟨v, t, by simpa [hresz] using hv, Owns.frame ho (fun b hb => hfrz b hb)⟩

theorem EnvOK.empty_total {m : Mem} {env : List (Var × Addr)} {e : Cnt} (h : EnvOK m [] env e) :
    e = 0 := by
  cases h
  rfl

theorem safety_args (sigs : List Sig) (f : Func) (hbf : ArgBorrowFree sigs f)
    (hc : checkFunc sigs f = .ok ()) :
    ∀ fuel, match run sigs fuel f.start.config with
      | .stuck _ => False
      | _ => True := by
  intro fuel
  obtain ⟨c, fl, hr, hk, _, _⟩ := func_runs sigs f hbf hc
  have := Reaches.run_not_stuck hr hk fuel
  revert this
  cases run sigs fuel f.start.config <;> simp

theorem no_leaks_args (sigs : List Sig) (f : Func) (hbf : ArgBorrowFree sigs f)
    (hc : checkFunc sigs f = .ok ()) (fuel : Nat) (d : Config)
    (hd : run sigs fuel f.start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 := by
  obtain ⟨c, fl, hr, hk, hI, hown⟩ := func_runs sigs f hbf hc
  have := Reaches.run_not_stuck hr hk fuel
  rw [hd] at this
  simp only at this
  subst this
  obtain ⟨e, hE, _, hA⟩ := hI
  have he := hE.empty_total
  subst he
  obtain ⟨v, t, hv, ho⟩ := hown
  exact ⟨v, t, fl, hv, ho, fun a => by simpa using hA.iff a⟩

theorem safety_program_args (p : Program) (hp : check p = true)
    (hbf : ∀ f ∈ p.funcs, ArgBorrowFree p.sigs f) :
    ∀ f ∈ p.funcs, ∀ fuel, match run p.sigs fuel f.start.config with
      | .stuck _ => False
      | _ => True := by
  intro f hf
  have hres : checkResult p = .ok () := by
    unfold check at hp
    cases h : checkResult p with
    | error e => simp [h] at hp
    | ok u => rfl
  unfold checkResult at hres
  have key : ∀ (l : List Func), l.forM (checkFunc p.sigs) = .ok () → ∀ g ∈ l, checkFunc p.sigs g = .ok () := by
    intro l
    induction l with
    | nil => intro _ g hg; simp at hg
    | cons x xs ih =>
      intro h g hg
      simp only [List.forM, Except.bind_eq_ok'] at h
      obtain ⟨u, hx, hxs⟩ := h
      rcases List.mem_cons.mp hg with rfl | hg
      · cases u; exact hx
      · exact ih hxs g hg
  exact safety_args p.sigs f (hbf f hf) (key p.funcs hres f hf)

theorem safety (sigs : List Sig) (f : Func) (hbf : BorrowFree f) (hc : checkFunc sigs f = .ok ()) :
    ∀ fuel, match run sigs fuel f.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_args sigs f (hbf.argBorrowFree sigs) hc

theorem no_leaks (sigs : List Sig) (f : Func) (hbf : BorrowFree f)
    (hc : checkFunc sigs f = .ok ()) (fuel : Nat) (d : Config)
    (hd : run sigs fuel f.start.config = .finished d) :
    ∃ v t n, d.result = some v ∧ Owns d.mem t v n ∧
      ∀ a, (d.mem a).isSome = true ↔ n a = 1 :=
  no_leaks_args sigs f (hbf.argBorrowFree sigs) hc fuel d hd

theorem safety_program (p : Program) (hp : check p = true)
    (hbf : ∀ f ∈ p.funcs, BorrowFree f) :
    ∀ f ∈ p.funcs, ∀ fuel, match run p.sigs fuel f.start.config with
      | .stuck _ => False
      | _ => True :=
  safety_program_args p hp fun f hf => (hbf f hf).argBorrowFree p.sigs

end MosaicCore
